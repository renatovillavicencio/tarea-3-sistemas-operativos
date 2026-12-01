// simulador.cpp
#include "simulador.hpp"

#include <pthread.h>
#include <signal.h>

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <thread>

namespace {

// Periodos de la simulación (en segundos simulados).
constexpr double PERIODO_CREACION = 2.0;
constexpr double INICIO_EVENTOS = 30.0;
constexpr double PERIODO_ELIMINACION = 5.0;
constexpr double PERIODO_ACCESO = 5.0;
constexpr uint32_t ANCHO_MAPA = 64;

std::string fmt(double v, int dec = 2) {
    std::ostringstream o;
    o << std::fixed << std::setprecision(dec) << v;
    return o.str();
}

std::string kb(uint64_t bytes) { return fmt(bytes / 1024.0) + " KB"; }

std::string pct(double frac) { return fmt(frac * 100.0) + "%"; }

// Compacta una lista de bloques en rangos: "10-19, 25, 40-42".
std::string rangos(const std::vector<int>& v, size_t maxRangos = 8) {
    if (v.empty()) return "-";
    std::vector<std::string> partes;
    size_t i = 0;
    while (i < v.size()) {
        size_t j = i;
        while (j + 1 < v.size() && v[j + 1] == v[j] + 1) ++j;
        partes.push_back(i == j ? std::to_string(v[i])
                                : std::to_string(v[i]) + "-" + std::to_string(v[j]));
        i = j + 1;
    }
    std::string s;
    for (size_t k = 0; k < partes.size() && k < maxRangos; ++k) s += (k ? ", " : "") + partes[k];
    if (partes.size() > maxRangos) s += ", ... (+" + std::to_string(partes.size() - maxRangos) + " tramos)";
    return s;
}

// Muestra una cadena de bloques: "5->6->9-> ... ->40".
std::string cadena(const std::vector<int>& v, size_t cabeza = 6, size_t cola = 2) {
    std::string s;
    if (v.size() <= cabeza + cola) {
        for (size_t i = 0; i < v.size(); ++i) s += (i ? "->" : "") + std::to_string(v[i]);
        return s;
    }
    for (size_t i = 0; i < cabeza; ++i) s += (i ? "->" : "") + std::to_string(v[i]);
    s += "-> ... ";
    for (size_t i = v.size() - cola; i < v.size(); ++i) s += "->" + std::to_string(v[i]);
    return s;
}

}  // namespace

Simulador::Simulador(const Config& c)
    : cfg_(c),
      disco_(c.discoMB * 1024ULL * 1024ULL, c.bloqueKB * 1024U, c.mecanismo),
      rng_(c.semilla) {}

double Simulador::t() const {
    return std::chrono::duration<double>(Reloj::now() - inicio_).count() / cfg_.escala;
}

Simulador::Reloj::duration Simulador::segs(double s) const {
    return std::chrono::duration_cast<Reloj::duration>(std::chrono::duration<double>(s * cfg_.escala));
}

// ---------------------------------------------------------------- hilos ----

void Simulador::hiloCreacion() {
    auto prox = inicio_;  // primer archivo en t = 0
    std::unique_lock<std::mutex> lk(mtx_);
    while (!cv_.wait_until(lk, prox, [this] { return terminado_; })) {
        crearArchivo();
        prox += segs(PERIODO_CREACION);
    }
}

void Simulador::hiloEliminacion() {
    auto prox = inicio_ + segs(INICIO_EVENTOS);
    std::unique_lock<std::mutex> lk(mtx_);
    while (!cv_.wait_until(lk, prox, [this] { return terminado_; })) {
        eliminarArchivo();
        prox += segs(PERIODO_ELIMINACION);
    }
}

void Simulador::hiloAcceso() {
    auto prox = inicio_ + segs(INICIO_EVENTOS);
    std::unique_lock<std::mutex> lk(mtx_);
    while (!cv_.wait_until(lk, prox, [this] { return terminado_; })) {
        accederArchivo();
        prox += segs(PERIODO_ACCESO);
    }
}

// Atiende Ctrl+C (SIGINT/SIGTERM) para terminar ordenadamente y mostrar
// las estadísticas. SIGUSR1 lo usa el hilo principal para despertarlo al final.
void Simulador::hiloSenales() {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGUSR1);
    int sig = 0;
    sigwait(&set, &sig);
    if (sig == SIGUSR1) return;
    std::lock_guard<std::mutex> lk(mtx_);
    if (!terminado_) {
        std::cout << "\n[t=" << std::setw(7) << fmt(t()) << "s] Señal recibida (Ctrl+C).\n";
        terminar("Interrumpida por el usuario (Ctrl+C)");
    }
}

// --------------------------------------------------------------- eventos ---

void Simulador::crearArchivo() {
    std::uniform_int_distribution<uint64_t> dist(cfg_.minKB * 1024ULL, cfg_.maxKB * 1024ULL);
    Archivo a;
    a.id = siguienteId_;
    std::ostringstream nom;
    nom << 'F' << std::setw(4) << std::setfill('0') << a.id;
    a.nombre = nom.str();
    a.tamBytes = dist(rng_);
    a.tCreacion = t();

    const ResultadoAsignacion res = disco_.asignar(a);
    std::cout << "\n[t=" << std::setw(7) << fmt(t()) << "s] CREAR    " << a.nombre << "  tamaño "
              << kb(a.tamBytes) << " (" << a.tamBytes << " B)\n";

    if (res != ResultadoAsignacion::Ok) {
        const EstadoLibre e = disco_.estadoLibre();
        std::ostringstream m;
        m << a.nombre << " (" << kb(a.tamBytes) << ") requiere " << a.bloquesTotales() << " bloques";
        if (a.bloquesIndice) m << " (" << a.bloquesDatos << " datos + " << a.bloquesIndice << " índice)";
        archivoFallido_ = m.str();
        if (res == ResultadoAsignacion::SinEspacio) {
            std::cout << "           !! NO HAY ESPACIO: se requieren " << a.bloquesTotales()
                      << " bloques y solo quedan " << e.libres << " libres.\n";
            terminar("Espacio insuficiente para crear " + a.nombre);
        } else {
            std::cout << "           !! FRAGMENTACIÓN EXTERNA: hay " << e.libres
                      << " bloques libres (suficientes), pero el mayor hueco contiguo es de "
                      << e.mayorHueco << " bloques y se requieren " << a.bloquesDatos << ".\n";
            terminar("Fragmentación externa impide asignar " + a.nombre + " de forma contigua");
        }
        return;
    }

    ++siguienteId_;
    ++creados_;
    archivos_[a.id] = a;
    std::cout << "           " << describirBloques(a) << '\n';
    registrarEstado("crear " + a.nombre);
    imprimirEstadoDisco();
    // Cada 10 s se muestra el directorio (seguimiento de bloques de cada archivo).
    if (creados_ % 5 == 0) imprimirDirectorio(cfg_.verbose ? archivos_.size() : 15);
}

void Simulador::eliminarArchivo() {
    std::cout << "\n[t=" << std::setw(7) << fmt(t()) << "s] ELIMINAR ";
    if (archivos_.empty()) {
        ++intentosEliminarVacio_;
        std::cout << "(no hay archivos para eliminar)\n";
        return;
    }
    std::uniform_int_distribution<size_t> dist(0, archivos_.size() - 1);
    auto it = std::next(archivos_.begin(), static_cast<long>(dist(rng_)));
    const Archivo a = it->second;
    disco_.liberar(a);
    archivos_.erase(it);
    ++eliminados_;
    std::cout << a.nombre << "  (" << kb(a.tamBytes) << ") libera " << a.bloquesTotales()
              << " bloques\n           liberados -> datos: " << rangos(a.bloques);
    if (!a.indices.empty()) std::cout << " | índice: " << rangos(a.indices);
    std::cout << '\n';
    registrarEstado("eliminar " + a.nombre);
    imprimirEstadoDisco();
}

void Simulador::accederArchivo() {
    std::cout << "\n[t=" << std::setw(7) << fmt(t()) << "s] ACCESO   ";
    if (archivos_.empty()) {
        std::cout << "(no hay archivos para acceder)\n";
        return;
    }
    std::uniform_int_distribution<size_t> dArch(0, archivos_.size() - 1);
    const Archivo& a = std::next(archivos_.begin(), static_cast<long>(dArch(rng_)))->second;
    std::uniform_int_distribution<uint64_t> dPos(0, a.tamBytes - 1);
    const ResultadoAcceso r = disco_.acceder(a, dPos(rng_));

    std::cout << a.nombre << "  posición lógica " << r.offset << " B (de " << a.tamBytes << " B)\n"
              << "           -> bloque lógico " << r.bloqueLogico << " (desplazamiento " << r.offsetEnBloque
              << " B; " << disco_.bytesDatosPorBloque() << " B de datos por bloque)\n";
    switch (disco_.mecanismo()) {
        case Mecanismo::Contigua:
            std::cout << "           -> cálculo directo: inicio(" << a.inicio << ") + " << r.bloqueLogico
                      << " = bloque " << r.bloqueFisico << '\n';
            break;
        case Mecanismo::Enlazada:
            std::cout << "           -> se siguen punteros desde el bloque " << a.inicio << ": "
                      << cadena(r.recorrido) << '\n';
            break;
        case Mecanismo::Indexada: {
            const uint32_t e = disco_.entradasPorIndice();
            std::cout << "           -> bloque índice n°" << r.bloqueLogico / e << " (físico "
                      << r.recorrido[r.recorrido.size() - 2] << "), entrada " << r.bloqueLogico % e
                      << "  |  recorrido: " << cadena(r.recorrido) << '\n';
            break;
        }
    }
    std::cout << "           -> UBICACIÓN FÍSICA: bloque " << r.bloqueFisico << ", dirección byte "
              << r.direccionFisica << " (0x" << std::hex << std::uppercase << r.direccionFisica
              << std::dec << ")\n"
              << "           -> ACCESOS A DISCO NECESARIOS: " << r.accesos << '\n';

    ++numAccesos_;
    sumaAccesos_ += r.accesos;
    minAccesos_ = numAccesos_ == 1 ? r.accesos : std::min<uint64_t>(minAccesos_, r.accesos);
    maxAccesos_ = std::max<uint64_t>(maxAccesos_, r.accesos);
    std::cout << "           (promedio acumulado de accesos: " << fmt(double(sumaAccesos_) / numAccesos_)
              << " en " << numAccesos_ << " localizaciones)\n";
}

// ------------------------------------------------------------- registro ----

void Simulador::registrarEstado(const std::string& evento) {
    const EstadoLibre e = disco_.estadoLibre();
    const double util = double(disco_.ocupados()) / disco_.numBloques();
    maxUtilizacion_ = std::max(maxUtilizacion_, util);
    ++muestrasFrag_;
    sumaFrag_ += e.fragExterna;
    maxFrag_ = std::max(maxFrag_, e.fragExterna);
    if (csv_) {
        csv_ << fmt(t()) << ',' << evento << ',' << archivos_.size() << ',' << disco_.ocupados() << ','
             << e.libres << ',' << fmt(util * 100) << ',' << e.huecos << ',' << e.mayorHueco << ','
             << fmt(e.fragExterna * 100) << '\n';
        csv_.flush();
    }
}

void Simulador::terminar(const std::string& motivo) {
    if (terminado_) return;
    terminado_ = true;
    motivo_ = motivo;
    tFin_ = t();
    cv_.notify_all();
}

// ------------------------------------------------------------- impresión ---

std::string Simulador::describirBloques(const Archivo& a) const {
    std::ostringstream o;
    switch (disco_.mecanismo()) {
        case Mecanismo::Contigua:
            o << "contigua: inicio=" << a.inicio << ", largo=" << a.bloquesDatos << " -> bloques "
              << rangos(a.bloques) << "  (sin punteros)";
            break;
        case Mecanismo::Enlazada:
            o << "enlazada: inicio=" << a.inicio << ", fin=" << a.fin << ", " << a.bloquesDatos
              << " bloques, cadena " << cadena(a.bloques) << "  (punteros: " << a.bloquesDatos << " x "
              << TAM_PUNTERO << " B = " << a.bloquesDatos * TAM_PUNTERO << " B)";
            break;
        case Mecanismo::Indexada:
            o << "indexada: " << a.bloquesIndice << " bloque(s) índice [" << rangos(a.indices) << "] -> "
              << a.bloquesDatos << " bloques de datos [" << rangos(a.bloques) << "]  (índice ocupa "
              << kb(uint64_t(a.bloquesIndice) * disco_.tamBloque()) << ")";
            break;
    }
    return o.str();
}

void Simulador::imprimirEstadoDisco() const {
    const EstadoLibre e = disco_.estadoLibre();
    std::cout << "           Disco: " << disco_.ocupados() << '/' << disco_.numBloques() << " bloques ocupados ("
              << pct(double(disco_.ocupados()) / disco_.numBloques()) << "), " << e.libres
              << " libres en " << e.huecos << " hueco(s), mayor hueco " << e.mayorHueco
              << " | Frag. externa: " << pct(e.fragExterna)
              << (disco_.mecanismo() == Mecanismo::Contigua ? "" : " (no impide asignar)") << '\n';

    const uint32_t ancho = std::min<uint32_t>(disco_.numBloques(), 4 * ANCHO_MAPA);
    const std::string m = disco_.mapa(ancho);
    const bool resumido = ancho < disco_.numBloques();
    for (size_t i = 0; i < m.size(); i += ANCHO_MAPA) {
        const uint64_t bloqueIni = resumido ? uint64_t(i) * disco_.numBloques() / ancho : i;
        std::cout << "           " << std::setw(7) << bloqueIni << " |" << m.substr(i, ANCHO_MAPA) << "|\n";
    }
}

void Simulador::imprimirDirectorio(size_t maxFilas) const {
    std::cout << "\n           ---- DIRECTORIO (" << archivos_.size() << " archivos) ----\n";
    size_t n = 0;
    for (const auto& [id, a] : archivos_) {
        if (n++ >= maxFilas) {
            std::cout << "           ... y " << archivos_.size() - maxFilas << " archivos más\n";
            break;
        }
        std::cout << "           " << a.nombre << "  " << std::setw(11) << kb(a.tamBytes) << "  "
                  << describirBloques(a) << '\n';
    }
    std::cout << "           -----------------------------------\n";
}

double Simulador::promedioTeoricoAccesos() const {
    // Promedio de accesos si se localizara cada bloque de cada archivo vigente.
    double suma = 0;
    uint64_t bloques = 0;
    const uint32_t e = disco_.entradasPorIndice();
    for (const auto& [id, a] : archivos_) {
        for (uint32_t i = 0; i < a.bloquesDatos; ++i) {
            switch (disco_.mecanismo()) {
                case Mecanismo::Contigua: suma += 1; break;
                case Mecanismo::Enlazada: suma += i + 1; break;
                case Mecanismo::Indexada: suma += i / e + 2; break;
            }
        }
        bloques += a.bloquesDatos;
    }
    return bloques ? suma / bloques : 0.0;
}

void Simulador::imprimirEstadisticas() const {
    const EstadoLibre e = disco_.estadoLibre();
    uint64_t bytesDatos = 0, overhead = 0, interna = 0;
    for (const auto& [id, a] : archivos_) {
        bytesDatos += a.tamBytes;
        if (disco_.mecanismo() == Mecanismo::Enlazada) overhead += uint64_t(a.bloquesDatos) * TAM_PUNTERO;
        if (disco_.mecanismo() == Mecanismo::Indexada) overhead += uint64_t(a.bloquesIndice) * disco_.tamBloque();
        interna += uint64_t(a.bloquesDatos) * disco_.bytesDatosPorBloque() - a.tamBytes;
    }
    const uint64_t capacidad = uint64_t(disco_.numBloques()) * disco_.tamBloque();

    std::cout << "\n\n================================ ESTADÍSTICAS FINALES ================================\n"
              << "Motivo de término        : " << motivo_ << '\n'
              << "Tiempo simulado          : " << fmt(tFin_) << " s\n"
              << "Mecanismo                : " << nombreMecanismo(disco_.mecanismo())
              << (disco_.mecanismo() == Mecanismo::Contigua ? " (first-fit)" : "") << '\n'
              << "Disco                    : " << cfg_.discoMB << " MB, bloques de " << cfg_.bloqueKB
              << " KB -> " << disco_.numBloques() << " bloques\n"
              << "Rango tamaño de archivos : " << cfg_.minKB << " - " << cfg_.maxKB << " KB\n";
    if (!archivoFallido_.empty()) std::cout << "Archivo no asignado      : " << archivoFallido_ << '\n';

    std::cout << "\n-- Archivos --\n"
              << "Creados                  : " << creados_ << '\n'
              << "Eliminados               : " << eliminados_ << '\n'
              << "Vigentes al terminar     : " << archivos_.size() << '\n';

    std::cout << "\n-- Utilización del disco --\n"
              << "Bloques ocupados         : " << disco_.ocupados() << " / " << disco_.numBloques() << " ("
              << pct(double(disco_.ocupados()) / disco_.numBloques()) << ")\n"
              << "Utilización máxima       : " << pct(maxUtilizacion_) << '\n'
              << "Datos reales de archivos : " << kb(bytesDatos) << " (" << pct(double(bytesDatos) / capacidad)
              << " de la capacidad)\n"
              << "Overhead punteros/índice : " << kb(overhead) << '\n'
              << "Fragmentación interna    : " << kb(interna) << " (espacio sin usar en el último bloque)\n";

    std::cout << "\n-- Fragmentación externa (1 - mayor hueco / bloques libres) --\n"
              << "Al terminar              : " << pct(e.fragExterna) << "  (" << e.libres << " bloques libres en "
              << e.huecos << " hueco(s), mayor hueco " << e.mayorHueco << ")\n"
              << "Promedio durante la sim. : " << pct(muestrasFrag_ ? sumaFrag_ / muestrasFrag_ : 0) << " ("
              << muestrasFrag_ << " mediciones)\n"
              << "Máxima registrada        : " << pct(maxFrag_) << '\n';
    if (disco_.mecanismo() != Mecanismo::Contigua)
        std::cout << "Nota: en asignación " << nombreMecanismo(disco_.mecanismo())
                  << " cualquier bloque libre sirve, por lo que la fragmentación externa\n"
                     "      se mide pero NO impide asignar archivos.\n";

    std::cout << "\n-- Accesos para localizar bloques --\n"
              << "Localizaciones simuladas : " << numAccesos_ << '\n';
    if (numAccesos_) {
        std::cout << "Promedio de accesos      : " << fmt(double(sumaAccesos_) / numAccesos_) << '\n'
                  << "Mínimo / máximo          : " << minAccesos_ << " / " << maxAccesos_ << '\n';
    }
    std::cout << "Promedio teórico         : " << fmt(promedioTeoricoAccesos())
              << " (si se localizara cada bloque de cada archivo vigente)\n";

    std::cout << "\n-- Estado final del disco --\n";
    imprimirEstadoDisco();
    imprimirDirectorio(cfg_.verbose ? archivos_.size() : 30);
    std::cout << "Registro de fragmentación/utilización guardado en: registro_fragmentacion.csv\n"
              << "======================================================================================\n";
}

// --------------------------------------------------------------- ejecutar --

void Simulador::ejecutar() {
    // Bloquear señales en todos los hilos; solo hiloSenales las atiende.
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGINT);
    sigaddset(&set, SIGTERM);
    sigaddset(&set, SIGUSR1);
    pthread_sigmask(SIG_BLOCK, &set, nullptr);

    csv_.open("registro_fragmentacion.csv");
    if (csv_) csv_ << "t_seg,evento,archivos,bloques_ocupados,bloques_libres,utilizacion_pct,huecos,mayor_hueco,frag_externa_pct\n";

    const uint32_t d = disco_.bytesDatosPorBloque();
    std::cout << "\n=== SIMULACIÓN: asignación " << nombreMecanismo(disco_.mecanismo()) << " ===\n"
              << "Disco " << cfg_.discoMB << " MB / bloque " << cfg_.bloqueKB << " KB = " << disco_.numBloques()
              << " bloques (0.." << disco_.numBloques() - 1 << ")\n"
              << "Puntero = " << TAM_PUNTERO << " B; datos útiles por bloque = " << d << " B";
    if (disco_.mecanismo() == Mecanismo::Indexada)
        std::cout << "; punteros a datos por bloque índice = " << disco_.entradasPorIndice()
                  << " (+1 enlace al siguiente índice)";
    std::cout << "\nCrear archivo cada " << PERIODO_CREACION << " s; desde t=" << INICIO_EVENTOS
              << " s eliminar y acceder cada " << PERIODO_ELIMINACION << " s";
    if (cfg_.escala != 1.0) std::cout << "  [escala de tiempo x" << cfg_.escala << "]";
    std::cout << "\nSemilla: " << cfg_.semilla << "   (Ctrl+C termina y muestra estadísticas)\n";
    std::cout << "Mapa: '.' libre, '#' datos, 'I' bloque índice" << (disco_.numBloques() > 4 * ANCHO_MAPA
                  ? " ('+' grupo parcialmente ocupado)" : "") << '\n';

    inicio_ = Reloj::now();
    std::thread tSen(&Simulador::hiloSenales, this);
    std::thread tCre(&Simulador::hiloCreacion, this);
    std::thread tEli(&Simulador::hiloEliminacion, this);
    std::thread tAcc(&Simulador::hiloAcceso, this);

    tCre.join();
    tEli.join();
    tAcc.join();
    pthread_kill(tSen.native_handle(), SIGUSR1);  // despertar al hilo de señales
    tSen.join();

    std::cout << std::flush;
    imprimirEstadisticas();
}
