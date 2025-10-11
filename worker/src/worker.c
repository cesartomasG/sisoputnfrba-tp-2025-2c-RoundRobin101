#include "../include/worker.h"
#include "../include/memoria.h"
#include "../include/interpreter.h"
#include "../include/innit.h"
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <utils/conexiones.h>

/*ORDEN

Creamos Worker - 59
Cargamos el config - 17
Ejecutamos el Worker - 240
Conexion al Storage - 96
Conexion al Master - 132
Manejar mensajes del Master - 192
Ejecutar Query - 153
Desalojar Query - 173
Eliminamos la config del Worker - 47
Eliminamos el Worker - 80
Capturar señales de interrupcion de Worker - 10

*/

worker_t* crear_worker(const char* config_path, uint32_t worker_id){

    worker_t* worker = malloc(sizeof(worker_t));

    // Asignamos el id del Worker
    worker->worker_id = worker_id;
    
    // Cargamos la configuración
    worker->config = cargar_worker_config(config_path);

    if(!worker->config){
        log_error(worker->config->logger, "Error al cargar el archivo de configuración");
        free(worker);
        exit(EXIT_FAILURE);
    }

    // Creamos la conexión con el Storage
    worker->storage_socket = conexion_worker_storage(worker);

    // Inicializamos la memoria interna - PENDIENTE

    // Creamos la conexión con el Master
    worker->master_socket = conexion_worker_master(worker);

    // Inicializamos el resto del Worker
    worker->ejecutando = true;
    worker->ejecutando_query = false;
    worker->query_id_actual = 0;
    worker->pc_actual= 0;
    pthread_mutex_init(&worker->mutex_ejecucion, NULL);

    log_info(worker->config->logger, "Worker %d inicializado correctamente", worker->worker_id);

    return worker;
}

worker_config_t* cargar_worker_config(const char* config_path){

    t_config* config = iniciar_config(config_path);

    worker_config_t* worker_config = malloc(sizeof(worker_config_t));

    worker_config->config = config;
    worker_config->ip_master = strdup(config_get_string_value(config, "IP_MASTER"));
    worker_config->puerto_master = config_get_int_value(config, "PUERTO_MASTER");
    worker_config->ip_storage = strdup(config_get_string_value(config, "IP_STORAGE"));
    worker_config->puerto_storage = config_get_int_value(config, "PUERTO_STORAGE");
    worker_config->tam_memoria = config_get_int_value(config, "TAM_MEMORIA");
    worker_config->retardo_memoria = config_get_int_value(config, "RETARDO_MEMORIA");
    worker_config->path_queries = strdup(config_get_string_value(config, "PATH_QUERIES"));
    worker_config->log_level = strdup(config_get_string_value(config, "LOG_LEVEL"));
    
    char* algoritmo_str = config_get_string_value(config, "ALGORITMO_REEMPLAZO");
    if(strcmp(algoritmo_str, "LRU") == 0){
        worker_config->algoritmo_reemplazo = ALGO_LRU;
    } else {
        worker_config->algoritmo_reemplazo = ALGO_CLOCK_M;
    }

    worker_config->logger = iniciar_logger(worker_config->log_level)

    log_info(worker_config->logger, "Configuración cargada exitosamente");

    return worker_config;
}

int ejecutar_worker(worker_t* worker){

    global_worker = worker;
    // signal(SIGINT, signal_handler_worker);
    // signal(SIGTERM, signal_handler_worker);
    
    // Conectamos el Worker al módulo Storage

    if(conexion_worker_storage(worker) < 0){
        return EXIT_FAILURE;
    }

    // Conectamos el Worker al módulo Master

    if(conexion_worker_master(worker) < 0){
        return EXIT_FAILURE;
    }

    // Manejamos mensajes del Master
    administrar_mensajes_master(worker);

    log_info(worker->config->logger, "Worker finalizando...");
    return EXIT_SUCCESS;

}

int conexion_worker_storage(worker_t* worker){
    
    int fd_storage = crear_conexion(worker->config->logger, worker->config->ip_storage, worker->config->puerto_storage);
    
     if (worker->storage_socket < 0) {
        log_error(worker->config->logger, "No se pudo conectar al Storage %s:%s", worker->config->ip_storage, worker->config->puerto_storage);
        return -1;
    }
    
    // Realizamos handshake
    enviar_tipo_cliente(worker->config->logger, fd_storage, WORKER);

    // Recibimos block_size de Storage
    t_paquete* paquete = recibir_paquete(worker->config->logger, fd_storage);

    if (paquete == NULL || paquete->codigo_operacion != BLOCK_SIZE) {
        log_error(logger, "No se recibió el block_size del Storage");
        if (paquete != NULL) eliminar_paquete(paquete);
        close(fd_storage);
        return -1;
    }

    worker->block_size = recv_valor_numerico(worker->config->logger, paquete);
    eliminar_paquete(paquete);

    // Logueamos conexión exitosa
    log_info(worker->config->logger, "Conectado al Storage exitosamente. Block size: %u bytes", worker->block_size);

    return fd_storage;
}

int conexion_worker_master(worker_t* worker){

    int fd_master = crear_conexion(worker->config->logger, worker->config->ip_master, worker->config->puerto_master);
    
    if (fd_master < 0) {
        log_error(logger, "No se pudo conectar al Master");
        return -1;
    }
    
    // Realizamos handshake
    enviar_tipo_cliente(worker->config->logger, fd_master, WORKER);
    
    // Enviar Worker ID
    send_valor_numerico(worker->config->logger, fd_master, WORKER, worker->worker_id);
    
    log_info(worker->config->logger, "Conectado al Master exitosamente con ID: %d", worker->worker_id);
    
    return fd_master;
}

// void administrar_mensajes_master(worker_t* worker){}

// int ejecutar_query(worker_t* worker, uint32_t query_id, const char* query_path, uint32_t pc){}

// void desalojar_query(worker_t* worker, uint32_t query_id){}

void destruir_worker_config(worker_config_t* config){
    if (config) {
        free(config->ip_master);
        free(config->ip_storage);
        free(config->path_queries);
        free(config->log_level);
        log_destroy(config->logger);
        config_destroy(config->config);
        free(config);
    }
}

void destruir_worker(worker_t* worker){
    if (worker) {
        log_trace(worker->config->logger, "Liberando conexión...");
        if (worker->master_socket >= 0) {
            cerrar_socket(worker->config->logger, worker->master_socket);
        }
        if (worker->storage_socket >= 0) {
            cerrar_socket(worker->config->logger, worker->storage_socket);
        }
        if (worker->memoria_interna) {
            destruir_memoria(worker->memoria_interna);
        }
        destruir_worker_config(worker->config);
        free(worker);
    }
}

int main(int argc, char* argv[]){

    // Verificamos cantidad de argumentos. En caso de enviar menos, tira error. En caso de ser correcto, guardamos los valores.

    if(argc != 3){
        fprintf("Error al inicializar el módulo Worker. Faltan argumentos.\n");
        return EXIT_FAILURE;
    }

    const char* config_path = argv[1];
    uint32_t worker_id = atoi(argv[2]);

    // Crea el módulo Worker en base a los parámetros recibidos
    worker_t* worker = crear_worker(config_path, worker_id);

    // Si existe un error al crearlo, finaliza.
    if(!worker){
        return EXIT_FAILURE;
    }

    // Ponemos en ejecución el módulo Worker
    int result = ejecutar_worker(worker);

    // Destruimos el Worker creado
    destruir_worker(worker);

    return result;

}
