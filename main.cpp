// main.cpp
// Tarea 3 - Sistemas Operativos (UDP)
// Simulación de asignación de archivos en almacenamiento secundario:
// contigua, enlazada e indexada.
#include "simulador.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <string>

#include <unistd.h>

namespace {

void salirPorEOF() {
    std::cerr << "\nEntrada finalizada (EOF). Saliendo sin simular.\n";
    std::exit(1);
}

// Si la entrada no es un terminal (p. ej. viene de un pipe), se muestra el
// valor leído para que la salida quede legible.
void eco(const std::string& linea) {
    if (!isatty(STDIN_FILENO)) std::cout << linea << '\n';
}

std::string recortar(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Lee un entero en [min, max]; repite la pregunta mientras la entrada sea inválida.
long long leerEntero(const std::string& pregunta, long long min, long long max) {
    while (true) {
        std::cout << pregunta << " [" << min << " - " << max << "]: " << std::flush;
        std::string linea;
        if (!std::getline(std::cin, linea)) salirPorEOF();
        linea = recortar(linea);
        eco(linea);
        if (linea.empty()) {
            std::cout << "  Error: debe ingresar un valor.\n";
            continue;
        }
        bool soloDigitos = std::all_of(linea.begin(), linea.end(), [](unsigned char c) { return std::isdigit(c); });
        if (!soloDigitos || linea.size() > 12) {
            std::cout << "  Error: '" << linea << "' no es un entero positivo válido.\n";
            continue;
        }
        const long long v = std::stoll(linea);
        if (v < min || v > max) {
            std::cout << "  Error: el valor debe estar entre " << min << " y " << max << ".\n";
            continue;
        }
        return v;
    }
}

bool esPotenciaDe2(long long v) { return v > 0 && (v & (v - 1)) == 0; }

Mecanismo leerMecanismo() {
    while (true) {
        std::cout << "Mecanismo de asignación (1 = contigua, 2 = enlazada, 3 = indexada): " << std::flush;
        std::string linea;
        if (!std::getline(std::cin, linea)) salirPorEOF();
        linea = recortar(linea);
        eco(linea);
        std::transform(linea.begin(), linea.end(), linea.begin(), [](unsigned char c) { return std::tolower(c); });
        if (linea == "1" || linea.rfind("contig", 0) == 0) return Mecanismo::Contigua;
        if (linea == "2" || linea.rfind("enlazad", 0) == 0) return Mecanismo::Enlazada;
        if (linea == "3" || linea.rfind("indexad", 0) == 0) return Mecanismo::Indexada;
        std::cout << "  Error: opción no válida. Escriba 1, 2, 3 o el nombre del mecanismo.\n";
    }
}

void uso(const char* prog) {
    std::cout << "Uso: " << prog << " [opciones]\n"
              << "  Los parámetros de la simulación se ingresan por teclado (stdin).\n"
              << "Opciones:\n"
              << "  -s, --semilla N   semilla del generador aleatorio (reproducible)\n"
              << "  -e, --escala X    escala de tiempo (1 = tiempo real; 0.1 = 10x más rápido)\n"
              << "  -v, --verbose     mostrar el directorio completo (todos los archivos)\n"
              << "  -h, --ayuda       mostrar esta ayuda\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    Config cfg;
    cfg.semilla = static_cast<unsigned>(std::time(nullptr));

    // Opciones de línea de comandos (opcionales).
    for (int i = 1; i < argc; ++i) {
        const std::string op = argv[i];
        try {
            if ((op == "-s" || op == "--semilla") && i + 1 < argc) {
                cfg.semilla = static_cast<unsigned>(std::stoul(argv[++i]));
            } else if ((op == "-e" || op == "--escala") && i + 1 < argc) {
                cfg.escala = std::stod(argv[++i]);
                if (cfg.escala < 0.001 || cfg.escala > 10) throw std::out_of_range("escala");
            } else if (op == "-v" || op == "--verbose") {
                cfg.verbose = true;
            } else if (op == "-h" || op == "--ayuda" || op == "--help") {
                uso(argv[0]);
                return 0;
            } else {
                std::cerr << "Opción no reconocida: " << op << "\n";
                uso(argv[0]);
                return 1;
            }
        } catch (const std::exception&) {
            std::cerr << "Valor inválido para " << op << " (escala válida: 0.001 a 10).\n";
            return 1;
        }
    }

    std::cout << "==============================================================\n"
              << "  Simulador de asignación de archivos en disco - SO Tarea 3\n"
              << "==============================================================\n";

    cfg.discoMB = static_cast<uint64_t>(leerEntero("Tamaño del disco en MB", 1, 4096));

    // Bloque: potencia de 2 en KB y que el disco tenga al menos 8 bloques.
    while (true) {
        const long long maxBloque = std::min<long long>(1024, static_cast<long long>(cfg.discoMB) * 1024 / 8);
        const long long b = leerEntero("Tamaño de bloque en KB (potencia de 2)", 1, std::max(1LL, maxBloque));
        if (!esPotenciaDe2(b)) {
            std::cout << "  Error: el tamaño de bloque debe ser potencia de 2 (1, 2, 4, 8, 16, ...).\n";
            continue;
        }
        cfg.bloqueKB = static_cast<uint32_t>(b);
        break;
    }
    const uint64_t numBloques = cfg.discoMB * 1024 / cfg.bloqueKB;
    std::cout << "  -> El disco se divide en " << numBloques << " bloques de " << cfg.bloqueKB << " KB.\n";

    cfg.mecanismo = leerMecanismo();

    // Rango de tamaños de archivo (KB). El máximo no puede superar la mitad del disco.
    const long long discoKB = static_cast<long long>(cfg.discoMB) * 1024;
    const long long maxArchivo = discoKB / 2;
    cfg.minKB = static_cast<uint32_t>(leerEntero("Tamaño MÍNIMO de archivo en KB", 1, maxArchivo));
    cfg.maxKB = static_cast<uint32_t>(leerEntero("Tamaño MÁXIMO de archivo en KB", cfg.minKB, maxArchivo));
    if (cfg.maxKB > discoKB / 10)
        std::cout << "  Aviso: archivos de hasta " << cfg.maxKB << " KB en un disco de " << discoKB
                  << " KB llenarán el disco rápidamente.\n";

    try {
        Simulador sim(cfg);
        sim.ejecutar();
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << '\n';
        return 1;
    }
    return 0;
}
