// simulador.hpp
// Motor de la simulación: tres hilos (creación, eliminación y acceso)
// que operan sobre el disco compartido protegido por un mutex.
#pragma once

#include "disco.hpp"

#include <chrono>
#include <condition_variable>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <string>

struct Config {
    uint64_t discoMB = 0;
    uint32_t bloqueKB = 0;
    Mecanismo mecanismo = Mecanismo::Contigua;
    uint32_t minKB = 0;
    uint32_t maxKB = 0;
    double escala = 1.0;     // 1.0 = tiempo real; 0.1 = 10 veces más rápido
    unsigned semilla = 0;
    bool verbose = false;    // imprimir tabla completa de bloques por archivo
};

class Simulador {
public:
    explicit Simulador(const Config& c);
    void ejecutar();

private:
    using Reloj = std::chrono::steady_clock;

    // Hilos
    void hiloCreacion();
    void hiloEliminacion();
    void hiloAcceso();
    void hiloSenales();

    // Eventos (se ejecutan con el mutex tomado)
    void crearArchivo();
    void eliminarArchivo();
    void accederArchivo();

    // Utilidades
    double t() const;                                   // segundos simulados
    Reloj::duration segs(double s) const;               // segundos simulados -> reales
    void registrarEstado(const std::string& evento);
    void terminar(const std::string& motivo);
    void imprimirEstadoDisco() const;
    void imprimirDirectorio(size_t maxFilas) const;
    void imprimirEstadisticas() const;
    std::string describirBloques(const Archivo& a) const;
    double promedioTeoricoAccesos() const;

    Config cfg_;
    Disco disco_;
    std::map<int, Archivo> archivos_;  // directorio: id -> FCB
    std::mt19937_64 rng_;

    std::mutex mtx_;
    std::condition_variable cv_;
    bool terminado_ = false;
    std::string motivo_;
    Reloj::time_point inicio_;
    double tFin_ = 0.0;

    // Estadísticas
    int siguienteId_ = 1;
    uint64_t creados_ = 0, eliminados_ = 0, intentosEliminarVacio_ = 0;
    uint64_t numAccesos_ = 0, sumaAccesos_ = 0, minAccesos_ = 0, maxAccesos_ = 0;
    uint64_t muestrasFrag_ = 0;
    double sumaFrag_ = 0.0, maxFrag_ = 0.0;
    double maxUtilizacion_ = 0.0;
    std::string archivoFallido_;
    std::ofstream csv_;
};
