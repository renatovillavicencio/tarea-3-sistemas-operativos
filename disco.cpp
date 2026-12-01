// disco.cpp
#include "disco.hpp"

#include <algorithm>
#include <stdexcept>

std::string nombreMecanismo(Mecanismo m) {
    switch (m) {
        case Mecanismo::Contigua: return "Contigua";
        case Mecanismo::Enlazada: return "Enlazada";
        case Mecanismo::Indexada: return "Indexada";
    }
    return "?";
}

Disco::Disco(uint64_t tamDiscoBytes, uint32_t tamBloqueBytes, Mecanismo m)
    : tamBloque_(tamBloqueBytes), mecanismo_(m), libres_(0) {
    if (tamBloqueBytes <= 2 * TAM_PUNTERO) throw std::invalid_argument("bloque demasiado pequeño");
    const uint64_t n = tamDiscoBytes / tamBloqueBytes; // división lógica en bloques
    if (n == 0) throw std::invalid_argument("disco sin bloques");
    dueno_.assign(n, LIBRE);
    tipo_.assign(n, TipoBloque::Libre);
    siguiente_.assign(n, NULO);
    libres_ = static_cast<uint32_t>(n);
}

uint32_t Disco::bytesDatosPorBloque() const {
    // En asignación enlazada cada bloque guarda al final un puntero al siguiente.
    if (mecanismo_ == Mecanismo::Enlazada) return tamBloque_ - TAM_PUNTERO;
    return tamBloque_;
}

uint32_t Disco::entradasPorIndice() const {
    // Un bloque índice guarda tamBloque/4 punteros; el último se usa para
    // enlazar con el siguiente bloque índice si el archivo es grande.
    return tamBloque_ / TAM_PUNTERO - 1;
}

void Disco::calcularRequisitos(uint64_t tamBytes, uint32_t& datos, uint32_t& indices) const {
    const uint64_t dpb = bytesDatosPorBloque();
    datos = static_cast<uint32_t>((tamBytes + dpb - 1) / dpb);
    if (datos == 0) datos = 1;
    indices = 0;
    if (mecanismo_ == Mecanismo::Indexada) {
        const uint32_t e = entradasPorIndice();
        indices = (datos + e - 1) / e;
    }
}

void Disco::ocupar(int b, int id, TipoBloque t) {
    dueno_[b] = id;
    tipo_[b] = t;
    siguiente_[b] = NULO;
    --libres_;
}

int Disco::buscarHuecoContiguo(uint32_t n) const {
    uint32_t largo = 0;
    for (uint32_t b = 0; b < numBloques(); ++b) {
        if (dueno_[b] == LIBRE) {
            if (++largo == n) return static_cast<int>(b - n + 1);
        } else {
            largo = 0;
        }
    }
    return NULO;
}

std::vector<int> Disco::tomarLibres(uint32_t n) const {
    std::vector<int> r;
    r.reserve(n);
    for (uint32_t b = 0; b < numBloques() && r.size() < n; ++b)
        if (dueno_[b] == LIBRE) r.push_back(static_cast<int>(b));
    return r;
}

ResultadoAsignacion Disco::asignar(Archivo& a) {
    uint32_t datos = 0, indices = 0;
    calcularRequisitos(a.tamBytes, datos, indices);
    a.bloquesDatos = datos;
    a.bloquesIndice = indices;
    a.bloques.clear();
    a.indices.clear();

    const uint32_t total = datos + indices;
    if (total > libres_) return ResultadoAsignacion::SinEspacio;

    switch (mecanismo_) {
        case Mecanismo::Contigua: {
            const int ini = buscarHuecoContiguo(datos);
            // Hay bloques libres suficientes, pero no juntos: fragmentación externa.
            if (ini == NULO) return ResultadoAsignacion::FragmentacionExterna;
            for (uint32_t i = 0; i < datos; ++i) {
                ocupar(ini + static_cast<int>(i), a.id, TipoBloque::Datos);
                a.bloques.push_back(ini + static_cast<int>(i));
            }
            a.inicio = ini;
            a.fin = ini + static_cast<int>(datos) - 1;
            break;
        }
        case Mecanismo::Enlazada: {
            a.bloques = tomarLibres(datos);
            for (uint32_t i = 0; i < datos; ++i) ocupar(a.bloques[i], a.id, TipoBloque::Datos);
            // Cada bloque apunta al siguiente; el último tiene puntero nulo.
            for (uint32_t i = 0; i + 1 < datos; ++i) siguiente_[a.bloques[i]] = a.bloques[i + 1];
            a.inicio = a.bloques.front();
            a.fin = a.bloques.back();
            break;
        }
        case Mecanismo::Indexada: {
            std::vector<int> elegidos = tomarLibres(total);
            a.indices.assign(elegidos.begin(), elegidos.begin() + indices);
            a.bloques.assign(elegidos.begin() + indices, elegidos.end());
            for (int b : a.indices) ocupar(b, a.id, TipoBloque::Indice);
            for (int b : a.bloques) ocupar(b, a.id, TipoBloque::Datos);
            // Repartir los punteros a datos entre los bloques índice y enlazarlos.
            const uint32_t e = entradasPorIndice();
            for (uint32_t k = 0; k < indices; ++k) {
                const uint32_t desde = k * e;
                const uint32_t hasta = std::min(datos, desde + e);
                contenidoIndice_[a.indices[k]] =
                    std::vector<int>(a.bloques.begin() + desde, a.bloques.begin() + hasta);
                if (k + 1 < indices) siguiente_[a.indices[k]] = a.indices[k + 1];
            }
            a.inicio = a.indices.front();
            a.fin = NULO;
            break;
        }
    }
    return ResultadoAsignacion::Ok;
}

void Disco::liberar(const Archivo& a) {
    auto liberarBloque = [this](int b) {
        dueno_[b] = LIBRE;
        tipo_[b] = TipoBloque::Libre;
        siguiente_[b] = NULO;
        ++libres_;
    };
    for (int b : a.bloques) liberarBloque(b);
    for (int b : a.indices) {
        contenidoIndice_.erase(b);
        liberarBloque(b);
    }
}

ResultadoAcceso Disco::acceder(const Archivo& a, uint64_t offset) const {
    ResultadoAcceso r;
    const uint32_t dpb = bytesDatosPorBloque();
    r.offset = offset;
    r.bloqueLogico = static_cast<uint32_t>(offset / dpb);
    r.offsetEnBloque = static_cast<uint32_t>(offset % dpb);

    switch (mecanismo_) {
        case Mecanismo::Contigua:
            // Acceso directo: bloque físico = inicio + bloque lógico. 1 lectura.
            r.bloqueFisico = a.inicio + static_cast<int>(r.bloqueLogico);
            r.recorrido.push_back(r.bloqueFisico);
            break;
        case Mecanismo::Enlazada: {
            // Hay que leer cada bloque anterior para obtener su puntero.
            int b = a.inicio;
            for (uint32_t i = 0; i < r.bloqueLogico; ++i) {
                r.recorrido.push_back(b);
                b = siguiente_[b];
            }
            r.recorrido.push_back(b);
            r.bloqueFisico = b;
            break;
        }
        case Mecanismo::Indexada: {
            // Se leen los bloques índice necesarios y luego el bloque de datos.
            const uint32_t e = entradasPorIndice();
            const uint32_t k = r.bloqueLogico / e;   // qué bloque índice
            const uint32_t pos = r.bloqueLogico % e; // qué entrada dentro de él
            int ib = a.inicio;
            for (uint32_t i = 0; i < k; ++i) {
                r.recorrido.push_back(ib);
                ib = siguiente_[ib];
            }
            r.recorrido.push_back(ib);
            r.bloqueFisico = contenidoIndice_.at(ib).at(pos);
            r.recorrido.push_back(r.bloqueFisico);
            break;
        }
    }
    r.accesos = static_cast<uint32_t>(r.recorrido.size());
    r.direccionFisica = static_cast<uint64_t>(r.bloqueFisico) * tamBloque_ + r.offsetEnBloque;
    return r;
}

EstadoLibre Disco::estadoLibre() const {
    EstadoLibre e;
    uint32_t largo = 0;
    for (uint32_t b = 0; b <= numBloques(); ++b) {
        if (b < numBloques() && dueno_[b] == LIBRE) {
            ++largo;
        } else if (largo > 0) {
            ++e.huecos;
            e.libres += largo;
            e.mayorHueco = std::max(e.mayorHueco, largo);
            largo = 0;
        }
    }
    e.fragExterna = e.libres == 0 ? 0.0 : 1.0 - static_cast<double>(e.mayorHueco) / e.libres;
    return e;
}

std::string Disco::mapa(uint32_t ancho) const {
    std::string s;
    const uint32_t n = numBloques();
    if (n <= ancho) {
        for (uint32_t b = 0; b < n; ++b) s += static_cast<char>(tipo_[b]);
        return s;
    }
    // Cada carácter resume un grupo: '.' todo libre, '#' todo ocupado, '+' mixto.
    for (uint32_t c = 0; c < ancho; ++c) {
        const uint64_t ini = static_cast<uint64_t>(c) * n / ancho;
        const uint64_t fin = static_cast<uint64_t>(c + 1) * n / ancho;
        uint64_t ocup = 0;
        for (uint64_t b = ini; b < fin; ++b) ocup += (dueno_[b] != LIBRE);
        s += ocup == 0 ? '.' : (ocup == fin - ini ? '#' : '+');
    }
    return s;
}
