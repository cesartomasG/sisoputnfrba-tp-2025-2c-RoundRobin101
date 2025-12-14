#ifndef MEMORIA_INTERNA_H_
#define MEMORIA_INTERNA_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include <time.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include <commons/bitarray.h>
#include <utils/protocolo.h>

// Estructura para identificar el algoritmo de reemplazo
typedef enum {
    LRU,
    CLOCK_M
} t_algoritmo_reemplazo;


// Estructura para identificar un File:Tag
typedef struct {
    char* nombre_file;
    char* tag;
} t_file_tag;

// Estructura de una página en memoria
typedef struct {
    uint32_t numero_pagina;
    uint32_t numero_marco;
    bool modificada;
    bool presente;
    uint32_t ultimo_acceso; // Para LRU
    uint8_t referencia;     // Para CLOCK-M (bit R)
    uint8_t modificacion;   // Para CLOCK-M (bit M)
} t_pagina;

// Estructura de tabla de páginas por File:Tag
typedef struct {
    t_file_tag* file_tag;
    t_list* paginas; // Lista de t_pagina
} t_tabla_paginas;

// Estructura de un marco de memoria
typedef struct {
    uint32_t numero_marco;
    bool ocupado;
    t_file_tag* file_tag;
    uint32_t numero_pagina;
    void* contenido;
} t_marco;

// Estructura principal de memoria interna
typedef struct {
    void* espacio_usuario;
    uint32_t tam_memoria;
    uint32_t tam_pagina;
    uint32_t cantidad_marcos;
    uint32_t retardo_memoria;
    t_algoritmo_reemplazo algoritmo_reemplazo;
    t_marco** marcos;
    t_list* tablas_paginas; // Lista de t_tabla_paginas
    uint32_t clock_puntero; // Para algoritmo CLOCK-M
    uint32_t contador_acceso; // Para LRU
    pthread_mutex_t mutex_memoria;
    t_log* logger;
} t_memoria_interna;

// ==================== FUNCIONES PRINCIPALES DE MEMORIA ====================
t_memoria_interna* memoria_crear(uint32_t tam_memoria, uint32_t tam_pagina, uint32_t retardo_memoria, t_algoritmo_reemplazo algoritmo_reemplazo, t_log* logger);
void memoria_destruir(t_memoria_interna* memoria);
bool memoria_escribir(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, void* contenido, uint32_t tamanio, uint32_t query_id, int fd_storage);
void* memoria_leer(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, uint32_t tamanio, uint32_t query_id, int fd_storage, op_code_t* codigo_error);

// ==================== FUNCIONES DE GESTION DE TABLAS Y PAGINAS ====================
t_tabla_paginas* memoria_obtener_tabla(t_memoria_interna* memoria, t_file_tag* file_tag);
t_tabla_paginas* memoria_crear_tabla(t_memoria_interna* memoria, t_file_tag* file_tag);
t_pagina* memoria_obtener_pagina(t_tabla_paginas* tabla, uint32_t numero_pagina);
void memoria_cargar_pagina(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t numero_pagina, void* contenido, uint32_t query_id, int fd_storage);
uint32_t memoria_traducir_direccion(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_logica, uint32_t query_id);

// ==================== FUNCIONES DE FILE:TAG ====================
t_file_tag* file_tag_crear(char* file_origen, char* tag_origen);
void file_tag_destruir(t_file_tag* file_tag);
bool file_tag_comparar(t_file_tag* ft1, t_file_tag* ft2);
char* file_tag_to_string(t_file_tag* file_tag);

// ==================== FUNCIONES DE ALGORITMOS DE REEMPLAZO ====================
uint32_t memoria_reemplazar_lru(t_memoria_interna* memoria, uint32_t query_id, int fd_storage, t_file_tag* file_tag_nuevo, uint32_t num_pag_nuevo);
uint32_t memoria_reemplazar_clock_m(t_memoria_interna* memoria, uint32_t query_id, int fd_storage, t_file_tag* file_tag_nuevo, uint32_t num_pag_nuevo);
bool escribir_pagina_modificada_storage(t_memoria_interna* memoria, t_marco* marco, t_pagina* pagina, uint32_t query_id, int fd_storage, t_log* logger);

// ==================== FUNCIONES AUXILIARES ====================
void memoria_liberar_marcos_file_tag(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t query_id);
t_marco* memoria_obtener_marco_libre(t_memoria_interna* memoria);
void memoria_aplicar_retardo(t_memoria_interna* memoria);
void* solicitar_bloque_storage(t_log* logger, int fd_storage, t_file_tag* file_tag, uint32_t numero_pagina, uint32_t tam_pagina, uint32_t query_id, op_code_t* error_code);
const char* algoritmo_to_string(t_algoritmo_reemplazo alg);

#endif /* MEMORIA_INTERNA_H_ */