#ifndef WORKER_H
#define WORKER_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <commons/log.h>
#include <commons/config.h>
#include <commons/string.h>
#include <unistd.h>
#include <utils/conexiones.h>
#include <utils/protocolo.h>
#include "memoria_interna.h"
#include "query_interpreter.h"

// Estructura del Worker

typedef struct {
    worker_config_t* config;
    t_log* logger;
    uint32_t worker_id;
    int master_socket;
    int storage_socket;
    uint32_t block_size;
    memoria_interna_t* memoria_interna;
    bool ejecutando;
    pthread_mutex_t mutex_ejecucion;
    // bool ejecutando_query;
    // uint32_t query_id_actual;
    // uint32_t pc_actual;
} worker_t;

// Estructura del archivo de configuracion del Worker

typedef struct {
    char* ip_master;
    int puerto_master;
    char* ip_storage;
    int puerto_storage;
    uint32_t tam_memoria;
    uint32_t retardo_memoria;
    replacement_algo_t algoritmo_reemplazo;
    char* path_queries;
    char* log_level;
    // t_log* logger;
    // t_config* config;
} worker_config_t;

// Algoritmos de reemplazo de páginas

typedef enum {
    ALGO_LRU,
    ALGO_CLOCK_M
} replacement_algo_t;

/*
typedef struct {
    uint32_t numero_marco;
    char* file_name;
    char* tag_name;
    uint32_t numero_pagina;
    bool presente;
    bool modificado;
    uint64_t ultimo_acceso;
    int bit_uso;
    int bit_modificado;
} page_table_entry_t;

typedef struct {
    char* file_name;
    char* tag_name;
    safe_list_t* page_table;
} file_tag_context_t;

// Estructura de la memoria interna

typedef struct {
    void* memoria;
    uint32_t total_size;
    uint32_t page_size;
    uint32_t total_frames;
    uint32_t used_frames;
    bool* frame_bitmap;
    safe_list_t* file_tag_contexts;
    pthread_mutex_t memory_mutex;
    uint32_t clock_pointer;
} memoria_interna_t;
*/

// ==================== CREACION Y DESTRUCCION DEL WORKER ====================
worker_t* crear_worker(const char* config_path, uint32_t worker_id);
void destruir_worker(worker_t* worker);

// ==================== CONFIGURACION Y LOGGER DEL WORKER ====================
worker_config_t* cargar_worker_config(const char* config_path);
t_log* crear_worker_logger(char* level_str);
void destruir_worker_config(worker_config_t* config);

// ==================== CONEXION DEL WORKER CON MODULOS MASTER Y STORAGE ====================
int conexion_worker_master(worker_t* worker);
int conexion_worker_storage(worker_t* worker);


int ejecutar_worker(worker_t* worker);
void administrar_mensajes_master(worker_t* worker);
int ejecutar_query(worker_t* worker, uint32_t query_id, const char* query_path, uint32_t pc);
void desalojar_query(worker_t* worker, uint32_t query_id);

#endif // WORKER_H
