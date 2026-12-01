CXX      = g++
CXXFLAGS = -Wall -Wextra -std=c++17 -O2
LDFLAGS  = -lpthread
SRC      = src/main.cpp src/disco.cpp src/simulador.cpp
HDR      = src/disco.hpp src/simulador.hpp
BIN      = simulador

all: $(BIN)

$(BIN): $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) $(SRC) -o $(BIN) $(LDFLAGS)

# Ejecuta una demo rápida (10x) con parámetros por defecto
demo: $(BIN)
	printf "4\n4\n1\n20\n200\n" | ./$(BIN) --escala 0.1 --semilla 7

# Prueba automática de consistencia de los 3 mecanismos
test: tests/test_disco.cpp src/disco.cpp src/disco.hpp
	$(CXX) $(CXXFLAGS) -Isrc tests/test_disco.cpp src/disco.cpp -o test_disco $(LDFLAGS)
	./test_disco

clean:
	rm -f $(BIN) test_disco registro_fragmentacion.csv

.PHONY: all demo test clean
