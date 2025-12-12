#include <utils/conexiones.h>
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/dictionary.h>
#include "innit.h"
#include "manejar_query_control.h"
#include "manejar_worker.h"
#include "master_globals.h"
#include "master_structures.h"
#include "planificador.h"

t_log* logger;

// Variable global para el ID de las Queries
int query_id_counter = 0;

// Mutex para proteger el acceso a la variable global
pthread_mutex_t mutex_query_id;

t_list* COLA_READY; 
pthread_mutex_t MUTEX_COLA_READY; 

t_list* COLA_EXEC; 
pthread_mutex_t MUTEX_COLA_EXEC; 

t_list* COLA_EXIT; 
pthread_mutex_t MUTEX_COLA_EXIT; 

sem_t SEM_TRABAJO_DISPONIBLE; 

t_algoritmo_selector g_selector_pcb = NULL;
// Inicialización de estructura de workers conectados
t_list* WORKERS_CONECTADOS = NULL;
pthread_mutex_t MUTEX_WORKERS;

// Aging globals
int TIEMPO_AGING_MS = 0;
int AGING_HABILITADO = 0;

// Mapeo FD Query_Control -> PCB
t_dictionary* MAP_FD_QC_TO_PCB = NULL;
pthread_mutex_t MUTEX_MAP_QC;

// Estructura para pasar información al thread de cliente
typedef struct {
    int fd_cliente;
    pthread_t thread_id;
} t_cliente_args;

void* manejar_cliente(void* arg) {
    t_cliente_args* args = (t_cliente_args*)arg;
    int fd_cliente = args->fd_cliente;
    pthread_t thread_id = args->thread_id;
    free(args);

    // El primer paquete que recibimos es el de identificación
    t_paquete* paquete_inicial = recibir_paquete(logger, fd_cliente);

    // Si la recepción falla, el cliente se desconectó
    if (paquete_inicial == NULL) {
        log_error(logger, "Cliente desconectado antes de la identificación.");
        liberar_conexion(logger, fd_cliente);
        return NULL;
    }
    
    // Inspeccionamos el código de operación para saber qué tipo de cliente es
    switch (paquete_inicial->codigo_operacion) {
        case QUERY_CONTROL:
            eliminar_paquete(paquete_inicial);
            manejar_query_control(logger, fd_cliente);
            break;
            
        case WORKER:
            eliminar_paquete(paquete_inicial);
            manejar_worker(logger, fd_cliente, thread_id);
            break;
            
        default:
            log_error(logger, "Tipo de cliente no válido. Desconectando.");
            eliminar_paquete(paquete_inicial);
            liberar_conexion(logger, fd_cliente);
            break;
    }
    return NULL;
}

int main(int argc, char* argv[]) {
	t_config* config;
    char* puerto_escucha;
    char* algoritmo_planificacion;
    char* tiempo_aging;

    if (argc != 2) {
        printf("Error al inicializar el módulo Master. Cantidad incorrecta de argumentos.\n");
        printf("Uso correcto: %s <archivo_config> <worker_id>\n", argv[0]);
        return EXIT_FAILURE;
    }
    char *archivo_config = argv[1];
    config = iniciar_config(archivo_config);

    logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));
    puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    algoritmo_planificacion = config_get_string_value(config, "ALGORITMO_PLANIFICACION");
    tiempo_aging = config_get_string_value(config, "TIEMPO_AGING");

    char* algoritmo = config_get_string_value(config, "ALGORITMO_PLANIFICACION");

    if (strcmp(algoritmo, "FIFO") == 0) {
        g_selector_pcb = &planificador_fifo;
    } else if (strcmp(algoritmo, "PRIORIDADES") == 0 || strcmp(algoritmo, "AGING") == 0) {
        //queda pendiente revisar esa planificacion y ver donde almacenar el aging
        g_selector_pcb = &planificador_prioridad;
    } else {
        log_error(logger, "Algoritmo de planificación no reconocido. Usando FIFO por defecto.");
        g_selector_pcb = &planificador_fifo;
    }


    // Loggeamos el valor de config
	log_trace(logger, "%s", config_get_string_value(config, "LOG_LEVEL"));
	log_debug(logger, "El puerto es: %s", puerto_escucha);
    log_debug(logger, "El algoritmo de planificacion es: %s", algoritmo_planificacion);
    log_debug(logger, "El tiempo de aging es: %s", tiempo_aging);

    int socket_escucha = iniciar_servidor(logger, puerto_escucha);
    if (socket_escucha==-1){
        log_error(logger, "No se pudo iniciar el MASTER en el puerto %s", puerto_escucha);
        return -1;
    }
    log_info(logger, "MASTER iniciado correctamente en PUERTO: %s.", puerto_escucha);

    if (pthread_mutex_init(&mutex_query_id, NULL) != 0) {
        log_error(logger, "Error al inicializar el mutex.");
        return 1;
    }

    // Inicializacion de la cola y la sincronizacion
    COLA_READY = list_create();
    pthread_mutex_init(&MUTEX_COLA_READY, NULL);
    // Semaforo binario o contador, inicializado en 0 (no hay PCBs listos)
    sem_init(&SEM_TRABAJO_DISPONIBLE, 0, 0); 

    // Inicializar workers conectados
    WORKERS_CONECTADOS = list_create();
    pthread_mutex_init(&MUTEX_WORKERS, NULL);

    // Inicializar mapeo FD Query_Control -> PCB
    MAP_FD_QC_TO_PCB = dictionary_create();
    pthread_mutex_init(&MUTEX_MAP_QC, NULL);

    // Inicializar colas de EXEC y EXIT
    COLA_EXEC = list_create();
    pthread_mutex_init(&MUTEX_COLA_EXEC, NULL);
    COLA_EXIT = list_create();
    pthread_mutex_init(&MUTEX_COLA_EXIT, NULL);

    // Lanzar thread de monitoreo master (consolidado: aging + desconexiones)
    pthread_t thread_monitor_id;
    t_monitor_params* params = malloc(sizeof(t_monitor_params));
    params->logger = logger;
    params->tiempo_aging_ms = atoi(tiempo_aging);
    // Setear globals
    TIEMPO_AGING_MS = params->tiempo_aging_ms;
    AGING_HABILITADO = (strcmp(algoritmo, "PRIORIDADES") == 0 || strcmp(algoritmo, "AGING") == 0);
    params->aging_habilitado = AGING_HABILITADO;
    
    if (pthread_create(&thread_monitor_id, NULL, thread_monitor_master, params) != 0) {
        log_error(logger, "Error al crear thread monitor master");
        return 1;
    }
    pthread_detach(thread_monitor_id);
    
    log_debug(logger, "Thread monitor master iniciado (aging por-PCB gestionado en cada PCB)");

    while (1) {
        int fd_cliente = esperar_cliente(logger, socket_escucha);
        if (fd_cliente != -1) {
            pthread_t thread;
            t_cliente_args* args = malloc(sizeof(t_cliente_args));
            args->fd_cliente = fd_cliente;
            args->thread_id = thread;  // Se asignará después de pthread_create
            
            pthread_create(&thread, NULL, manejar_cliente, args);
            args->thread_id = thread;  // Actualizar con el thread real

            pthread_detach(thread);
        } else{
            log_error(logger, "Error al aceptar cliente");
        }
    }
    
    // Cierre del servidor (solo si el programa termina)
    terminar_programa(socket_escucha, logger, config);

    return 0;
}
