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
    t_estado_compartido* estado;
    pthread_t thread_escuchador;
} worker_t;

// Estructura del archivo de configuracion del Worker
typedef struct {
    char* ip_master;
    int puerto_master;
    char* ip_storage;
    int puerto_storage;
    uint32_t tam_memoria;
    uint32_t retardo_memoria;
    t_algoritmo_reemplazo algoritmo_reemplazo;
    char* path_queries;
    char* log_level;
    // t_log* logger;
    // t_config* config;
} worker_config_t;

// Estructura de estado compartido entre threads
typedef struct {
    bool ejecutando_query;           // ¿Hay una query ejecutándose?
    bool solicitud_desalojo;         // ¿El Master pidió desalojo?
    bool hay_pcb_pendiente;          // ¿Llegó un nuevo PCB?
    uint32_t query_id_pendiente;     // ID de la query pendiente
    char* path_query_pendiente;      // Path de la query pendiente
    uint32_t pc_pendiente;           // PC de la query pendiente
    pthread_mutex_t mutex;
    pthread_cond_t cond_pcb;         // Señal: llegó un PCB nuevo
} t_estado_compartido;

// ==================== CREACION Y DESTRUCCION DEL WORKER ====================
worker_t* crear_worker(const char* config_path, uint32_t worker_id);
void destruir_worker(worker_t* worker);

// ==================== CONFIGURACION Y LOGGER DEL WORKER ====================
t_log* crear_worker_logger(char* level_str);
worker_config_t* cargar_worker_config(const char* config_path);
void destruir_worker_config(worker_config_t* config);

// ==================== CONEXION DEL WORKER CON MODULOS MASTER Y STORAGE ====================
int conexion_worker_master(worker_t* worker);
int conexion_worker_storage(worker_t* worker);

// ==================== ESCUCHAR MASTER Y EJECUTAR QUERIES ====================
int ejecutar_worker(worker_t* worker);
void worker_ejecutar_queries(t_worker* worker);
void* worker_escuchar_master(void* arg);

// ==================== AUXILIARES ====================
int es_numero(const char *str);
int validar_cantidad_argumentos(int argc, char* argv[]);
void signal_handler_worker(int signum);

#endif // WORKER_H
