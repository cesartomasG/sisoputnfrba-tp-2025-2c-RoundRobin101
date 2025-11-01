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

// Estructura del archivo de configuracion del Worker
typedef struct {
    char* ip_master;
    char* puerto_master;
    char* ip_storage;
    char* puerto_storage;
    uint32_t tam_memoria;
    uint32_t retardo_memoria;
    t_algoritmo_reemplazo algoritmo_reemplazo;
    char* path_queries;
    char* log_level;
} t_worker_config;

// Estructura de estado compartido entre threads
typedef struct t_estado_compartido {
    bool ejecutando_query;           // ¿Hay una query ejecutándose?
    bool solicitud_desalojo;         // ¿El Master pidió desalojo?
    bool hay_pcb_pendiente;          // ¿Llegó un nuevo PCB?
    uint32_t query_id_pendiente;     // ID de la query pendiente
    char* path_query_pendiente;      // Path de la query pendiente
    uint32_t pc_pendiente;           // PC de la query pendiente
    pthread_mutex_t mutex;
    pthread_cond_t cond_pcb;         // Señal: llegó un PCB nuevo
} t_estado_compartido;

// Estructura del Worker
typedef struct {
    t_worker_config* config;
    t_log* logger;
    uint32_t worker_id;
    int master_socket;
    int storage_socket;
    uint32_t block_size;
    t_memoria_interna* memoria_interna;
    bool ejecutando;
    pthread_mutex_t mutex_ejecucion;
    t_estado_compartido* estado;
    pthread_t thread_escuchador;
} t_worker;

// ==================== CREACION Y DESTRUCCION DEL WORKER ====================
t_worker* crear_worker(char* config_path, uint32_t worker_id);
void destruir_worker(t_worker* worker);

// ==================== CONFIGURACION Y LOGGER DEL WORKER ====================
t_log* crear_worker_logger(char* level_str);
t_worker_config* cargar_worker_config(char* config_path);
void destruir_worker_config(t_worker_config* config);

// ==================== CONEXION DEL WORKER CON MODULOS MASTER Y STORAGE ====================
int conexion_worker_master(t_worker* worker);
int conexion_worker_storage(t_worker* worker);

// ==================== ESCUCHAR MASTER Y EJECUTAR QUERIES ====================
int ejecutar_worker(t_worker* worker);
void worker_ejecutar_queries(t_worker* worker);
void* worker_escuchar_master(void* arg);

// ==================== AUXILIARES ====================
int es_numero(const char *str);
bool validar_cantidad_argumentos(int argc, char* argv[]);
void signal_handler_worker(int signum);

#endif // WORKER_H
