# Tarea 3 - Sistemas Operativos

Integrantes: Renato Villavicencio, Tomás Hernández

Video: https://drive.google.com/drive/folders/1B07-Q6paUN7Yc90h84Od41I67blI-HbU?usp=drive_link

Para esta tarea hicimos un simulador de cómo el sistema operativo asigna espacio en disco a los archivos. Implementamos los tres métodos que vimos en clases: asignación contigua, enlazada e indexada. El disco se divide en bloques y el programa crea un archivo cada 2 segundos. A partir de los 30 segundos, cada 5 segundos elimina un archivo y simula un acceso a otro. La simulación termina cuando llega un archivo que no cabe, y en ese momento se muestran las estadísticas.

## Cómo compilar y ejecutar

Lo probamos en Linux con g++ 13. Basta con hacer:

```bash
make
./simulador
```

Si se quiere compilar a mano, el comando es:

```bash
g++ -Wall -Wextra -std=c++17 src/main.cpp src/disco.cpp src/simulador.cpp -o simulador -lpthread
```

Al partir, el programa pide por teclado:

- Tamaño del disco en MB (entre 1 y 4096).
- Tamaño de bloque en KB. Tiene que ser potencia de 2 (1, 2, 4, 8...) y el disco debe quedar con al menos 8 bloques.
- Mecanismo: se puede escribir 1, 2 o 3, o el nombre (contigua, enlazada, indexada).
- Tamaño mínimo y máximo de los archivos en KB. El mínimo tiene que ser menor o igual al máximo, y ninguno puede pasar de la mitad del disco.

Si se ingresa algo inválido (letras, negativos, valores fuera de rango, un bloque que no es potencia de 2), el programa avisa qué está mal y vuelve a preguntar.

También agregamos algunas opciones que nos sirvieron para probar:

- `-s N`: fija la semilla del random, para repetir exactamente la misma simulación.
- `-e X`: cambia la velocidad. Por ejemplo, `-e 0.1` corre 10 veces más rápido. Igual muestra los tiempos "simulados" (2 s, 30 s, 5 s).
- `-v`: muestra todos los archivos del directorio y no solo los primeros.

Ejemplos:

```bash
printf "8\n4\n1\n20\n300\n" | ./simulador -s 11    # contigua, disco de 8 MB, bloques de 4 KB, archivos de 20 a 300 KB
make demo                                          # demo rápida
make test                                          # prueba automática
```

Con Ctrl+C se puede cortar la simulación en cualquier momento y se muestran igual las estadísticas.

Para la demo usamos 8 MB, bloques de 4 KB y archivos de 20 a 300 KB, que dura un par de minutos. Para mostrar la indexada con más de un bloque índice por archivo usamos 16 MB, bloques de 1 KB y archivos de 200 a 400 KB.

## Archivos

- `src/main.cpp`: lectura y validación de los parámetros.
- `src/disco.hpp` y `src/disco.cpp`: la clase `Disco`, con los bloques y los tres mecanismos (asignar, liberar, acceder y cálculo de fragmentación).
- `src/simulador.hpp` y `src/simulador.cpp`: los hilos, los eventos periódicos y las estadísticas.
- `tests/test_disco.cpp`: una prueba que hicimos para verificar que todo cuadre.

## Cómo funciona

### El disco

El disco se divide en `tamaño disco / tamaño bloque` bloques, numerados desde 0. Para cada bloque guardamos:

- de qué archivo es (`-1` si está libre);
- si es un bloque de datos o un bloque índice;
- el puntero que tendría guardado (el siguiente bloque en la enlazada, o el siguiente bloque índice en la indexada).

Además hay un directorio con una entrada por archivo: nombre, tamaño, bloque de inicio y la lista de bloques que ocupa. Así sabemos siempre qué bloques tiene cada archivo.

En pantalla se va mostrando un mapa del disco, donde `.` es libre, `#` es datos e `I` es un bloque índice.

### Los tres mecanismos

Consideramos que un puntero ocupa 4 bytes.

**Contigua:** busca el primer hueco donde quepa el archivo completo (first-fit). El directorio guarda dónde empieza y cuántos bloques tiene. Para llegar al bloque lógico i basta con sumar `inicio + i`, así que siempre es 1 acceso.

**Enlazada:** usa cualquier bloque libre. Cada bloque guarda al final un puntero al siguiente, por lo que en cada bloque caben 4 bytes menos de datos y a veces un archivo necesita un bloque extra. Para llegar al bloque i hay que leer los i bloques anteriores siguiendo los punteros, o sea, i + 1 accesos.

**Indexada:** también usa cualquier bloque libre, pero además ocupa bloques índice con los punteros a los datos. Si el archivo es muy grande y no cabe en un solo índice, usamos varios índices enlazados (el último puntero de cada índice apunta al siguiente). Para llegar a un bloque se lee el índice que corresponde y después el bloque de datos. Normalmente son 2 accesos, y uno más por cada índice que haya que saltar.

Asumimos que la entrada del directorio ya está en memoria, así que no la contamos como acceso.

### Acceso a una posición

Cada 5 segundos se elige un archivo y un byte al azar dentro de él. Con eso se calcula a qué bloque lógico corresponde y se busca el bloque físico recorriendo los punteros o índices reales del disco. En pantalla se muestra el bloque físico, la dirección en bytes, los bloques que se fueron leyendo y cuántos accesos se necesitaron.

### Fragmentación externa

Después de cada creación o eliminación calculamos:

```
fragmentación externa = 1 - (hueco libre más grande / total de bloques libres)
```

Si todo el espacio libre está junto da 0 %, y mientras más repartido esté, más se acerca a 100 %. Todo se va guardando en `registro_fragmentacion.csv` por si se quiere graficar.

En la contigua esto sí importa, porque puede pasar que haya espacio suficiente en total pero no un hueco lo bastante grande, y ahí la simulación termina. En la enlazada y la indexada también la medimos, pero no afecta, porque cualquier bloque libre sirve.

### Hilos

Usamos un hilo para crear archivos, otro para eliminar, otro para los accesos y uno más para atender el Ctrl+C. Como todos modifican el mismo disco, lo protegimos con un mutex. Para los tiempos usamos `condition_variable::wait_until`, calculando cada instante desde el inicio del programa para que no se vaya desfasando.

### Cuándo termina y qué muestra

Termina si no quedan bloques suficientes para el archivo nuevo, si en la contigua no hay un hueco lo bastante grande, o si se presiona Ctrl+C. Al final se muestra:

- por qué terminó;
- cuántos archivos se crearon y eliminaron;
- cuánto del disco se usó, incluyendo lo que ocupan los punteros e índices y la fragmentación interna;
- la fragmentación externa final, promedio y máxima;
- el promedio de accesos para encontrar los bloques;
- el mapa final del disco.

## Decisiones que tomamos

- Elegimos first-fit en la contigua porque es lo más simple y deja ver bien cómo aparece la fragmentación externa.
- En la enlazada y la indexada tomamos los primeros bloques libres que se encuentran. Al principio los archivos quedan juntos, pero cuando se empiezan a borrar quedan repartidos por el disco.
- Los índices enlazados fueron necesarios porque con bloques chicos (1 KB) un índice solo alcanza para 255 punteros.
- Los tamaños de archivo se sortean en bytes y no en KB exactos, para que haya algo de fragmentación interna.
- Hicimos la prueba de `make test` porque queríamos estar seguros de que los accesos llegaban al bloque correcto. Crea y borra archivos al azar muchas veces y revisa que todo cuadre.
