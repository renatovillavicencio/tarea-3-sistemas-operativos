// disco.hpp
// Representación lógica del disco dividido en bloques y de los tres
// mecanismos de asignación de archivos: contigua, enlazada e indexada.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

enum class Mecanismo { Contigua, Enlazada, Indexada };

std::string nombreMecanismo(Mecanismo m);

// Tamaño de un puntero a bloque, en bytes (direcciones de 32 bits).
constexpr uint32_t TAM_PUNTERO = 4;
// Valor usado para marcar "sin dueño" (bloque libre) o "puntero nulo".
constexpr int LIBRE = -1;
constexpr int NULO = -1;

// Tipo de contenido de cada bloque físico (para el mapa del disco).
enum class TipoBloque : char { Libre = '.', Datos = '#', Indice = 'I' };

// Entrada de directorio (FCB) de un archivo simulado.
struct Archivo {
    int id = 0;
    std::string nombre;
    uint64_t tamBytes = 0;        // tamaño lógico del archivo
    uint32_t bloquesDatos = 0;    // bloques que contienen datos
    uint32_t bloquesIndice = 0;   // bloques índice (solo indexada)
    int inicio = NULO;            // contigua/enlazada: 1er bloque de datos
                                  // indexada: 1er bloque índice
    int fin = NULO;               // enlazada: último bloque (como en el libro)
    std::vector<int> bloques;     // seguimiento: bloques de datos en orden lógico
    std::vector<int> indices;     // seguimiento: bloques índice en orden
    double tCreacion = 0.0;

    uint32_t bloquesTotales() const { return bloquesDatos + bloquesIndice; }
};

// Resultado de localizar una posición lógica (byte) de un archivo.
struct ResultadoAcceso {
    uint64_t offset = 0;          // posición lógica pedida (byte)
    uint32_t bloqueLogico = 0;    // n° de bloque lógico dentro del archivo
    uint32_t offsetEnBloque = 0;  // desplazamiento dentro de ese bloque
    int bloqueFisico = NULO;      // bloque físico donde está el byte
    uint64_t direccionFisica = 0; // dirección en bytes dentro del disco
    uint32_t accesos = 0;         // lecturas de bloques necesarias
    std::vector<int> recorrido;   // bloques leídos, en orden
};

// Estado del espacio libre (para medir fragmentación externa).
struct EstadoLibre {
    uint32_t libres = 0;      // bloques libres totales
    uint32_t huecos = 0;      // n° de tramos contiguos libres
    uint32_t mayorHueco = 0;  // tamaño del mayor tramo libre (bloques)
    double fragExterna = 0.0; // 1 - mayorHueco/libres  (0 = sin fragmentación)
};

enum class ResultadoAsignacion { Ok, SinEspacio, FragmentacionExterna };

class Disco {
public:
    Disco(uint64_t tamDiscoBytes, uint32_t tamBloqueBytes, Mecanismo m);

    uint32_t numBloques() const { return static_cast<uint32_t>(dueno_.size()); }
    uint32_t tamBloque() const { return tamBloque_; }
    Mecanismo mecanismo() const { return mecanismo_; }
    uint32_t libres() const { return libres_; }
    uint32_t ocupados() const { return numBloques() - libres_; }

    // Bytes útiles de datos por bloque (enlazada reserva espacio para el puntero).
    uint32_t bytesDatosPorBloque() const;
    // Punteros a datos que caben en un bloque índice (el último se reserva
    // para enlazar con el siguiente bloque índice: esquema enlazado).
    uint32_t entradasPorIndice() const;

    // Calcula cuántos bloques de datos e índice necesita un archivo.
    void calcularRequisitos(uint64_t tamBytes, uint32_t& datos, uint32_t& indices) const;

    // Asigna bloques al archivo según el mecanismo. Completa los campos
    // bloquesDatos, bloquesIndice, inicio, fin, bloques e indices.
    ResultadoAsignacion asignar(Archivo& a);

    // Libera todos los bloques del archivo.
    void liberar(const Archivo& a);

    // Localiza el bloque físico de una posición lógica recorriendo las
    // estructuras del disco (punteros / bloques índice), partiendo solo
    // desde la entrada de directorio (inicio).
    ResultadoAcceso acceder(const Archivo& a, uint64_t offset) const;

    EstadoLibre estadoLibre() const;

    // Mapa del disco como texto; si hay más bloques que 'ancho', cada
    // carácter resume un grupo de bloques.
    std::string mapa(uint32_t ancho) const;

private:
    // Busca el primer tramo libre de al menos n bloques (first-fit).
    int buscarHuecoContiguo(uint32_t n) const;
    // Toma n bloques libres cualesquiera (los primeros libres que encuentre).
    std::vector<int> tomarLibres(uint32_t n) const;
    void ocupar(int b, int id, TipoBloque t);

    uint32_t tamBloque_;
    Mecanismo mecanismo_;
    uint32_t libres_;
    std::vector<int> dueno_;          // id del archivo dueño o LIBRE
    std::vector<TipoBloque> tipo_;    // contenido del bloque
    std::vector<int> siguiente_;      // puntero almacenado en el bloque
                                      // (enlazada: sgte. bloque de datos;
                                      //  indexada: sgte. bloque índice)
    std::map<int, std::vector<int>> contenidoIndice_; // punteros de cada bloque índice
};
