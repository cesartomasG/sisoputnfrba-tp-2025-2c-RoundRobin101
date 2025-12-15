// linea para crear la ruta storage con un superconfig de ejemplo
// mkdir /home/utnso/storage && echo -e "FS_SIZE=65536\nBLOCK_SIZE=16" > /home/utnso/storage/superblock.config

#include "innit.h"
#include "storage_functions.h"
#include "storage_operations.h"
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <errno.h>
#include <utils/conexiones.h>

t_log* logger;
int block_size;
int total_blocks;
char* punto_montaje_global; // Punto de montaje del FS
int retardo_operacion_global; // Retardo para operaciones (microsegundos)
int retardo_acceso_bloque_global; // Retardo para acceso a bloque (microsegundos)

// Variables para tracking de workers
static int worker_count = 0;
static pthread_mutex_t worker_mutex = PTHREAD_MUTEX_INITIALIZER;

// Variables globales para cleanup
static int g_socket_escucha = -1;
static t_config* g_config = NULL;
static volatile sig_atomic_t g_running = 1;

void signal_handler(int signum) {
    if (signum == SIGINT || signum == SIGTERM) {
        log_info(logger, "Señal de terminación recibida. Cerrando servidor...");
        g_running = 0;
        
        // Cerrar el socket para desbloquear accept()
        if (g_socket_escucha != -1) {
            shutdown(g_socket_escucha, SHUT_RDWR);
        }
    }
}

void* manejar_cliente(void* arg) {
    int fd_cliente = *(int*) arg;
    free(arg);

    // Enviar BLOCK_SIZE al Worker
    send_valor_numerico(logger, fd_cliente, BLOCK_SIZE, block_size);

    // Recibir WORKER_ID del Worker
    t_paquete* paquete_handshake = recibir_paquete(logger, fd_cliente);
    if (paquete_handshake == NULL || paquete_handshake->codigo_operacion != WORKER) {
        log_error(logger, "Error en handshake con Worker");
        liberar_conexion(logger, fd_cliente);
        return NULL;
    }

    int offset = 0;
    uint32_t worker_id = buffer_read_uint32(paquete_handshake->buffer, &offset);
    eliminar_paquete(paquete_handshake);
    
    pthread_mutex_lock(&worker_mutex);
    worker_count++;
    pthread_mutex_unlock(&worker_mutex);
    
    // LOG OBLIGATORIO - CONEXIÓN DE WORKER
    log_info(logger, "## Se conecta el Worker %u - Cantidad de Workers: %d", worker_id, worker_count);
    
    while (g_running) {
        t_paquete* paquete = recibir_paquete(logger, fd_cliente);
        if (paquete == NULL) {
            break; // desconectado
        }

        op_code_t op = paquete->codigo_operacion;
        if (op >= CREATE && op <= END && storage_handlers[op] != NULL) {
            storage_handlers[op](logger, fd_cliente, paquete);
        } else {
            log_error(logger, "Operacion desconocida recibida: %d", op);
        }

        eliminar_paquete(paquete);
    }

    pthread_mutex_lock(&worker_mutex);
    worker_count--;
    pthread_mutex_unlock(&worker_mutex);
    // LOG OBLIGATORIO - DESCONEXIÓN DE WORKER
    log_info(logger, "## Se desconecta el Worker %d - Cantidad de Workers: %d", worker_id, worker_count);
    liberar_conexion(logger, fd_cliente);
    return NULL;
}

int main(int argc, char* argv[]) {
	
    t_config* config;
    char* puerto_escucha;
    char* fresh_start;
    char* punto_montaje;
    int retardo_operacion;
    int retardo_acceso_bloque;

    if (argc != 2) {
        fprintf(stderr, "Uso: %s <archivo_config>\n", argv[0]);
        return EXIT_FAILURE;
    }
    char *archivo_config = argv[1];
    config = iniciar_config(archivo_config);
    if (!config) {
        fprintf(stderr, "Fallo al cargar la configuración '%s'\n", archivo_config);
        return EXIT_FAILURE;
    }

    g_config = config;

    logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));
    puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    fresh_start = config_get_string_value(config, "FRESH_START");
    punto_montaje = config_get_string_value(config, "PUNTO_MONTAJE");
    punto_montaje_global = punto_montaje; // Guardar en global
    retardo_operacion = config_get_int_value(config, "RETARDO_OPERACION");
    retardo_acceso_bloque = config_get_int_value(config, "RETARDO_ACCESO_BLOQUE");
    retardo_operacion_global = retardo_operacion;
    retardo_acceso_bloque_global = retardo_acceso_bloque;

    log_trace(logger, "LOG LEVEL: %s", config_get_string_value(config, "LOG_LEVEL"));
    log_debug(logger, "El puerto es: %s", puerto_escucha);
    log_debug(logger, "Fresh start: %s", fresh_start);
    log_debug(logger, "Punto de montaje: %s", punto_montaje);
    log_debug(logger, "Retardo operacion: %d", retardo_operacion);
    log_debug(logger, "Retardo acceso bloque: %d", retardo_acceso_bloque);

    // Crear estructura mínima de storage si no existe
    //TODO: Poner FS_SIZE y BLOCK_SIZE en variables globales
    char superblock_path[512];
    const char *superblock_config = "FS_SIZE=65536\nBLOCK_SIZE=16\n";
    snprintf(superblock_path, sizeof(superblock_path), "%s/%s", punto_montaje, SUPERBLOCK_FILE);

    // Crear directorio
    if (mkdir(punto_montaje, 0777) == 0) {
        log_debug(logger, "Directorio creado: %s", punto_montaje);
    } else {
        if (errno != EEXIST) { 
            log_error(logger, "No se pudo crear el directorio '%s': %s", punto_montaje, strerror(errno)); 
            config_destroy(config);
            log_destroy(logger);
            return EXIT_FAILURE;
        }
    }
    // Crear/abrir archivo
    int superblock_fd = open(superblock_path, O_CREAT | O_RDWR | O_TRUNC, 0666);
    if (superblock_fd == -1) {
        log_error(logger, "No se pudo abrir el archivo '%s': %s", superblock_path, strerror(errno));
    } else {
        // Escribir contenido
        if (write(superblock_fd, superblock_config, strlen(superblock_config)) == -1) {
            log_error(logger, "No se pudo escribir en el archivo '%s': %s", superblock_path, strerror(errno));
        } else {
            log_debug(logger, "Archivo creado: %s", SUPERBLOCK_FILE);
        }
        close(superblock_fd);
    }

    int socket_escucha = iniciar_servidor(logger, puerto_escucha);
    if (socket_escucha == -1){
        log_error(logger, "No se pudo iniciar el STORAGE en el puerto %s", puerto_escucha);
        config_destroy(config);
        log_destroy(logger);
        return EXIT_FAILURE;
    }

    g_socket_escucha = socket_escucha;

    if (inicializar_storage(punto_montaje, fresh_start, logger, &block_size, &total_blocks)==-1){
        log_error(logger, "Fallo el montaje.");
        terminar_programa(socket_escucha, logger, config);
        return EXIT_FAILURE;
    }
    log_debug(logger, "Montaje inicializado correctamente.");

    // Inicializamos sincronización de FS
    storage_sync_init();

    // Registrar manejadores de señales después de inicializar todo
    signal(SIGINT, signal_handler);   // Ctrl+C
    signal(SIGTERM, signal_handler);  // kill

    log_info(logger, "STORAGE iniciado correctamente en PUERTO: %s. Punto de montaje: %s.", puerto_escucha, punto_montaje);
    
    while (g_running) {
        int fd = esperar_cliente(logger, socket_escucha);
        if (fd != -1) {
            int* fd_cliente = malloc(sizeof(int));
            *fd_cliente = fd;
            
            pthread_t thread;
            pthread_create(&thread, NULL, manejar_cliente, fd_cliente);
            pthread_detach(thread);
        } else {
            if (g_running) {
            log_error(logger, "Error al aceptar worker");
            }
        }
    }
    
    // Cleanup ordenado
    log_debug(logger, "Iniciando shutdown del servidor...");
    
    // Esperar un momento para que los threads terminen
    log_debug(logger, "Esperando finalización de workers...");
    sleep(1);

    log_info(logger, "Storage finalizado correctamente");

    // Cierre del servidor (solo si el programa termina)
    storage_sync_destroy();
    terminar_programa(socket_escucha, logger, config);

    return EXIT_SUCCESS;
}

