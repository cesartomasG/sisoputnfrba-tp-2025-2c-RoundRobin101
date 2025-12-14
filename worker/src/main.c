#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <signal.h>
#include "worker.h"

static t_worker* global_worker = NULL;

// ==================== FUNCIONES AUXILIARES ====================

int es_numero(const char *str) {
    for (int i = 0; str[i] != '\0'; i++) {
        if (!isdigit((unsigned char)str[i])) {
            return 0; // contiene un carácter no numérico
        }
    }
    return 1;
}

bool validar_cantidad_argumentos(int argc, char* argv[]) {

    if(argc != 3){
        printf("Error al inicializar el módulo Worker. Cantidad incorrecta de argumentos.\n");
        printf("Uso correcto: %s <archivo_config> <worker_id>\n", argv[0]);
        return false;
    }

    // Verificamos que el archivo de configuración exista
    FILE *archivo = fopen(argv[1], "r");
    if (archivo == NULL) {
        fprintf(stderr, "Error: no se pudo abrir el archivo de configuración '%s'.\n", argv[1]);
        return false;
    }
    fclose(archivo);

    // Verificar que el worker_id sea un número entero válido
    if (!es_numero(argv[2])) {
        printf("Error: el worker_id debe ser un número entero (recibido: '%s').\n", argv[2]);
        return false;
    }

    return true;
}

void signal_handler_worker(int signum) {
    if (global_worker) {
        global_worker->ejecutando = false;
        global_worker->estado->ejecutando_query = false;
        log_info(global_worker->logger, "Señal recibida, finalizando Worker...");
    }

    exit(0);
}

// ==================== MAIN PRINCIPAL DEL WORKER ====================

int main(int argc, char* argv[]){

    // Verificamos cantidad de argumentos. En caso de ser incorrecto, finalizamos. En caso de ser correcto, guardamos los valores.
    if (!validar_cantidad_argumentos(argc, argv)) {
        return EXIT_FAILURE;
    }

    char* config_path = argv[1];
    uint32_t worker_id = atoi(argv[2]);

    // Creamos e inicializamos el módulo Worker en base a los parámetros recibidos
    t_worker* worker = crear_worker(config_path, worker_id);

    // Si existe un error al crearlo, finaliza.
    if(!worker){
        printf("Error al inicializar el módulo Worker\n");
        return EXIT_FAILURE;
    }

    // Ponemos en ejecución el módulo Worker
    int result = ejecutar_worker(worker);

    // Destruimos el Worker creado
    destruir_worker(worker);

    return result;

}

// ==================== CREACION Y DESTRUCCION DEL WORKER ====================

t_worker* crear_worker(char* config_path, uint32_t worker_id){

    t_worker* worker = malloc(sizeof(t_worker));
    if (worker == NULL) {
        printf("Error al asignar memoria para el Worker\n");
        return NULL;
    }

    // Asignamos el id del Worker
    worker->worker_id = worker_id;

    // Cargamos la configuración
    worker->config = cargar_worker_config(config_path);

    if (!worker->config) {
        // Crear logger mínimo para poder loguear
        t_log* logger_temp = log_create("worker.log", "WORKER", true, LOG_LEVEL_INFO);
        log_error(logger_temp, "Error al cargar el archivo de configuración");
        log_destroy(logger_temp);
        free(worker);
        return NULL;
    }

    // Creamos el logger
    worker->logger = crear_worker_logger(worker->config->log_level);
    
    if (worker->logger == NULL) {
        printf("Error al crear el logger del Worker\n");
        destruir_worker_config(worker->config);
        free(worker);
        return NULL;
    }

    // Inicializamos el resto del Worker
    worker->master_socket = -1;
    worker->storage_socket = -1;
    worker->block_size = 0;
    worker->ejecutando = false;
    worker->memoria_interna = NULL;
    
    if(pthread_mutex_init(&worker->mutex_ejecucion, NULL) != 0) {
        log_error(worker->logger, "Error al inicializar el mutex del Worker");
        destruir_worker(worker);
        return NULL;
    }
    

    // Inicializar estado compartido
    worker->estado = malloc(sizeof(t_estado_compartido));
    
    if (worker->estado == NULL) {
        log_error(worker->logger, "Error al asignar memoria para el estado compartido");
        destruir_worker(worker);
        return NULL;
    }
    worker->estado->ejecutando_query = false;
    worker->estado->solicitud_desalojo = false;
    worker->estado->hay_pcb_pendiente = false;
    worker->estado->query_id_pendiente = 0;
    worker->estado->path_query_pendiente = NULL;
    worker->estado->pc_pendiente = 0;
    
    if(pthread_mutex_init(&worker->estado->mutex, NULL) != 0) {
        log_error(worker->logger, "Error al inicializar el mutex del estado compartido");
        destruir_worker(worker);
        return NULL;
    }
    
    if(pthread_cond_init(&worker->estado->cond_pcb, NULL) != 0) {
        log_error(worker->logger, "Error al inicializar la condición del estado compartido");
        destruir_worker(worker);
        return NULL;
    }

    worker->thread_escuchador = 0;
    
    log_info(worker->logger, "Worker inicializado correctamente. ID: %d", worker->worker_id);

    return worker;
}

void destruir_worker(t_worker* worker) {
    if (worker == NULL) return;
    
    log_info(worker->logger, "Finalizando Worker %d", worker->worker_id);

    // Señalizar que debe terminar
    worker->ejecutando = false;

    // Despertar el thread si está esperando en la condición
    if (worker->estado) {
        pthread_mutex_lock(&worker->estado->mutex);
        pthread_cond_signal(&worker->estado->cond_pcb);
        pthread_mutex_unlock(&worker->estado->mutex);
    }

    // Cerrar el socket para desbloquear recibir_paquete()
    if (worker->master_socket >= 0) {
        shutdown(worker->master_socket, SHUT_RDWR);
    }

    // Esperar a que el thread termine limpiamente
    if (worker->thread_escuchador) {
        pthread_join(worker->thread_escuchador, NULL);
        log_trace(worker->logger, "Thread escuchador finalizado correctamente");
    }
    
    if (worker->master_socket >= 0) {
        liberar_conexion(worker->logger, worker->master_socket);
    }
    
    if (worker->storage_socket >= 0) {
        liberar_conexion(worker->logger, worker->storage_socket);
    }
    
    if (worker->memoria_interna != NULL) {
        memoria_destruir(worker->memoria_interna);
    }

    // Liberar estado compartido
    if (worker->estado) {
        if (worker->estado->path_query_pendiente) {
            free(worker->estado->path_query_pendiente);
            worker->estado->path_query_pendiente = NULL;
        }
        pthread_mutex_destroy(&worker->estado->mutex);
        pthread_cond_destroy(&worker->estado->cond_pcb);
        free(worker->estado);
    }
    
    pthread_mutex_destroy(&worker->mutex_ejecucion);
    
    destruir_worker_config(worker->config);
    log_destroy(worker->logger);
    free(worker);
}

// ==================== CONFIGURACION Y LOGGER DEL WORKER ====================

t_log* crear_worker_logger(char* level_str){
   
    bool log_level_is_default = false;
    t_log_level level = log_level_from_string(level_str);

    if (level == -1){
        level = LOG_LEVEL_INFO;
        log_level_is_default = true;
    }

    t_log* logger = log_create("worker.log", "WORKER", true, level);

    // Solo logueamos la advertencia si el nivel fue forzado a default
    if (log_level_is_default) {
        log_warning(logger, "Nivel de log en la configuracion no es valido ('%s'). Usando 'INFO' por defecto.", level_str);
    }

    return logger;
}

t_worker_config* cargar_worker_config(char* config_path){

    t_config* config = config_create(config_path);

    if(config == NULL){
        printf("No se pudo leer el archivo de configuración: %s", config_path);
        return NULL;
    }

    t_worker_config* worker_config = malloc(sizeof(t_worker_config));

    worker_config->ip_master        = strdup(config_get_string_value(config, "IP_MASTER"));
    worker_config->puerto_master    = strdup(config_get_string_value(config, "PUERTO_MASTER"));
    worker_config->ip_storage       = strdup(config_get_string_value(config, "IP_STORAGE"));
    worker_config->puerto_storage   = strdup(config_get_string_value(config, "PUERTO_STORAGE"));
    worker_config->tam_memoria      = config_get_int_value(config, "TAM_MEMORIA");
    worker_config->retardo_memoria  = config_get_int_value(config, "RETARDO_MEMORIA");
    worker_config->path_queries     = strdup(config_get_string_value(config, "PATH_SCRIPTS"));
    worker_config->log_level        = strdup(config_get_string_value(config, "LOG_LEVEL"));

    char* algoritmo_str = config_get_string_value(config, "ALGORITMO_REEMPLAZO");
    if(strcmp(algoritmo_str, "LRU") == 0){
        worker_config->algoritmo_reemplazo = LRU;
    } else {
        worker_config->algoritmo_reemplazo = CLOCK_M;
    }

    config_destroy(config);

    return worker_config;
}

void destruir_worker_config(t_worker_config* config){
    if (config) {
        free(config->ip_master);
        free(config->puerto_master);
        free(config->ip_storage);
        free(config->puerto_storage);
        free(config->path_queries);
        free(config->log_level);
        free(config);
    }
}

// ==================== CONEXION DEL WORKER CON MODULOS MASTER Y STORAGE ====================

int conexion_worker_storage(t_worker* worker){
    log_info(worker->logger, "Conectando con Storage en IP: %s - PUERTO: %s", worker->config->ip_storage, worker->config->puerto_storage);

    int fd_storage = crear_conexion(worker->logger, worker->config->ip_storage, worker->config->puerto_storage);
    
     if (fd_storage < 0) {
        log_error(worker->logger, "No se pudo conectar al Storage %s:%s", worker->config->ip_storage, worker->config->puerto_storage);
        return -1;
    }
    
    worker->storage_socket = fd_storage;

    // Recibimos block_size de Storage
    t_paquete* paquete = recibir_paquete(worker->logger, fd_storage);

    if (paquete == NULL || paquete->codigo_operacion != BLOCK_SIZE) {
        log_error(worker->logger, "No se recibió el block_size del Storage");
        if (paquete != NULL) eliminar_paquete(paquete);
        close(fd_storage);
        return -1;
    }

	
	// Enviar Worker ID
    send_valor_numerico(worker->logger, fd_storage, WORKER, worker->worker_id);

    worker->block_size = recv_valor_numerico(worker->logger, paquete);
    eliminar_paquete(paquete);
    if (worker->block_size <= 0 || worker->config->tam_memoria % worker->block_size != 0) {
        log_error(worker->logger, "Block size inválido recibido del Storage: %u bytes", worker->block_size);
        close(fd_storage);
        return -1;
    }

    // Logueamos conexión exitosa
    log_info(worker->logger, "Conectado al Storage exitosamente. Block size: %u bytes", worker->block_size);

    // Creamos memoria interna con el tamaño de página igual al block_size
    worker->memoria_interna = memoria_crear(worker->config->tam_memoria, 
                                            worker->block_size,
                                            worker->config->retardo_memoria,
                                            worker->config->algoritmo_reemplazo,
                                            worker->logger);
    
    if (worker->memoria_interna == NULL) {
        log_error(worker->logger, "Error al crear memoria interna");
        return -1;
    }

    return fd_storage;
}

int conexion_worker_master(t_worker* worker){

    log_info(worker->logger, "Conectando con Master en IP: %s - PUERTO: %s", worker->config->ip_master, worker->config->puerto_master);
    
    int fd_master = crear_conexion(worker->logger, worker->config->ip_master, worker->config->puerto_master);
    
    if (fd_master < 0) {
        log_error(worker->logger, "No se pudo conectar al Master");
        return -1;
    }
    
    worker->master_socket = fd_master;

    // Realizamos handshake
    enviar_tipo_cliente(worker->logger, fd_master, WORKER);
    
    // Enviar Worker ID
    send_valor_numerico(worker->logger, fd_master, WORKER, worker->worker_id);
    
    log_info(worker->logger, "Conectado al Master exitosamente. Worker ID: %d", worker->worker_id);
    
    return fd_master;
}

// ==================== EJECUCION DEL WORKER ====================

int ejecutar_worker(t_worker* worker){

    global_worker = worker;
    signal(SIGINT, signal_handler_worker);
    signal(SIGTERM, signal_handler_worker);

    // Conectamos primero al Storage
    if(conexion_worker_storage(worker) < 0){
        log_error(worker->logger, "Error al conectar al Storage");
        // NO llamar destruir_worker aquí, lo hace el caller
        return EXIT_FAILURE;
    }

    // Conectamos al Master
    if(conexion_worker_master(worker) < 0){
        log_error(worker->logger, "Error al conectar al Master");
        // NO llamar destruir_worker aquí, lo hace el caller
        return EXIT_FAILURE;
    }

    log_info(worker->logger, "Worker %d listo para recibir queries", worker->worker_id);
    worker->ejecutando = true;

    // Creamos el hilo que escucha los mensajes del Master
    if (pthread_create(&worker->thread_escuchador, NULL, worker_escuchar_master, worker) != 0) {
        log_error(worker->logger, "Error al crear thread escuchador");
        worker->ejecutando = false;
        return EXIT_FAILURE;
    }
    
    // Hilo principal que ejecuta queries
    worker_ejecutar_queries(worker);
    
    // Esperar a que termine el hilo escuchador
    pthread_join(worker->thread_escuchador, NULL);

    return EXIT_SUCCESS;
}

// ==================== HILO PRINCIPAL - EJECUCION DE QUERIES ====================

void worker_ejecutar_queries(t_worker* worker) {
    
    while (worker->ejecutando) {
        pthread_mutex_lock(&worker->estado->mutex);
        
        // Esperar a que llegue un PCB
        while (!worker->estado->hay_pcb_pendiente && worker->ejecutando) {
            pthread_cond_wait(&worker->estado->cond_pcb, &worker->estado->mutex);
        }
        
        if (!worker->ejecutando) {

            if (worker->estado->hay_pcb_pendiente && worker->estado->path_query_pendiente) {
                
                log_warning(worker->logger, "Worker finalizando con PCB pendiente sin procesar. Query %d (%s) no será ejecutada.", worker->estado->query_id_pendiente, worker->estado->path_query_pendiente);
                
                 if (worker->master_socket >= 0) {
                    // Enviar mensaje de error al Master
                    // El Master deberá reenviar el PCB a otro Worker o finalizar con error
                    send_valor_numerico(worker->logger, worker->master_socket, OPERATION_ERROR, worker->estado->query_id_pendiente);
                }
                
                // Liberamos el path
                free(worker->estado->path_query_pendiente);
                worker->estado->path_query_pendiente = NULL;
                worker->estado->hay_pcb_pendiente = false;
            }

            pthread_mutex_unlock(&worker->estado->mutex);
            break;
        }
        
        // Extraer datos del PCB pendiente
        uint32_t query_id = worker->estado->query_id_pendiente;
        char* path_query = worker->estado->path_query_pendiente;
        uint32_t pc = worker->estado->pc_pendiente;
        
        worker->estado->hay_pcb_pendiente = false;
        worker->estado->path_query_pendiente = NULL; // Ya lo tomamos
        worker->estado->ejecutando_query = true;
        worker->estado->solicitud_desalojo = false;
        
        pthread_mutex_unlock(&worker->estado->mutex);
        
        // LOG OBLIGATORIO - RECEPCIÓN DE QUERY
        log_info(worker->logger, "## Query %d: Se recibe la Query. El path de operaciones es: %s", query_id, path_query);
        
        // Crear contexto y ejecutar
        t_contexto_query* contexto = query_crear_contexto(query_id, path_query, pc, worker->logger, worker->memoria_interna, worker->master_socket, worker->storage_socket, worker->estado);

        if (contexto != NULL) {
            // Ejecutar query (bloqueante, pero verifica desalojo después de cada instrucción)
            query_ejecutar(contexto);
            
            // Verificar resultado
            if (contexto->desalojada) {
                // Query fue desalojada, enviar PC al Master
                send_valor_numerico(worker->logger, worker->master_socket, PCB, contexto->pc);
            } else if (contexto->codigo_error != OPERATION_OK) {
                // Query finalizó con error, enviamos código de error al Master
                log_error(worker->logger, "## Query %d: Finalizó con error - %s", query_id, storage_error_to_string(contexto->codigo_error));
                
                // Enviar error al Master
                send_valor_numerico(worker->logger, worker->master_socket, contexto->codigo_error, query_id);
            } else {
                // Query finalizó normalmente
            } 
            
            query_destruir_contexto(contexto);
        } else {
            // Error al crear contexto (archivo no encontrado, etc.)
            log_error(worker->logger, "## Query %d: Error al crear contexto", query_id);
            send_valor_numerico(worker->logger, worker->master_socket, PATH_NO_ENCONTRADO, query_id);
            //return;
        }
        
        free(path_query);
        
        pthread_mutex_lock(&worker->estado->mutex);
        worker->estado->ejecutando_query = false;
        pthread_mutex_unlock(&worker->estado->mutex);
    }
}

// ==================== HILO ESCUCHADOR - RECIBE MENSAJES DEL MASTER ====================

void* worker_escuchar_master(void* arg) {

    t_worker* worker = (t_worker*)arg;

    log_trace(worker->logger, "Thread escuchador iniciado");
    
    while (worker->ejecutando) {
        
        t_paquete* paquete = recibir_paquete(worker->logger, worker->master_socket);
        
        if (paquete == NULL) {
            log_warning(worker->logger, "Desconexión del Master detectada");
            worker->ejecutando = false;
            
            // Despertar al thread principal si está esperando
            pthread_mutex_lock(&worker->estado->mutex);
            pthread_cond_signal(&worker->estado->cond_pcb);
            pthread_mutex_unlock(&worker->estado->mutex);
            break;
        }

        pthread_mutex_lock(&worker->estado->mutex);

        switch (paquete->codigo_operacion) {
            case PCB: {
                // Recibir información de la Query a ejecutar
                int offset = 0;
                uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
                char* path_script = buffer_read_string(paquete->buffer, &offset);
                uint32_t pc = buffer_read_uint32(paquete->buffer, &offset);
                
                log_trace(worker->logger, "Thread escuchador: recibido PCB Query %d", query_id);

                // Concatenamos el path_script con el path_queries
                char* path_query = malloc(strlen(worker->config->path_queries) + 1 + strlen(path_script) + 1);
                sprintf(path_query, "%s/%s", worker->config->path_queries, path_script);
                free(path_script);

                // Guardar en estado compartido
                worker->estado->query_id_pendiente = query_id;
                if (worker->estado->path_query_pendiente) {
                    free(worker->estado->path_query_pendiente);
                }
                worker->estado->path_query_pendiente = path_query; // No liberar, se usa después
                worker->estado->pc_pendiente = pc;
                worker->estado->hay_pcb_pendiente = true;
                
                // Señalizar al thread principal que hay un PCB nuevo
                pthread_cond_signal(&worker->estado->cond_pcb);
                
                break;
            }
            
            case DESALOJAR_QUERY: {
                // Master solicita desalojar la query actual
                log_info(worker->logger, "Thread escuchador: Master solicita desalojo");
                worker->estado->solicitud_desalojo = true;
                // El thread principal verifica este flag después de cada instrucción
                break;
            }
            
            case END: {
                // Master solicita apagar el Worker
                log_info(worker->logger, "Thread escuchador: Master solicita finalización");
                worker->ejecutando = false;
                pthread_cond_signal(&worker->estado->cond_pcb);
                break;
            }
            
            default:
                log_warning(worker->logger, "Thread escuchador: op_code desconocido: %d", paquete->codigo_operacion);
                break;
        }
        
        pthread_mutex_unlock(&worker->estado->mutex);
        eliminar_paquete(paquete);

    }

    log_trace(worker->logger, "Thread escuchador finalizado");
    return NULL;
}
