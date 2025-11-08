#include "innit.h"
#include "storage_functions.h"
#include "storage_operations.h"
#include <pthread.h>
#include <utils/conexiones.h>

t_log* logger;
int block_size;
int total_blocks;

void* manejar_cliente(void* arg) {
    int fd_cliente = *(int*) arg;
    free(arg);

    log_debug(logger, "Se conectó un Worker. mostrando ID.");

    send_valor_numerico(logger, fd_cliente, BLOCK_SIZE, block_size);

    while (1) {
        t_paquete* paquete = recibir_paquete(logger, fd_cliente);
        if (paquete == NULL) {
            log_debug(logger, "Worker desconectado. Finalizando.");
            liberar_conexion(logger, fd_cliente);
            break;
        }

        op_code_t op = paquete->codigo_operacion;
        if (op >= CREATE && op <= END && storage_handlers[op] != NULL) {
            storage_handlers[op](logger, fd_cliente, paquete);
        } else {
            log_error(logger, "Operacion desconocida recibida: %d", op);
        }

        eliminar_paquete(paquete);
    }

    return NULL;
}

int main(int argc, char* argv[]) {
	
    t_config* config;
    char* puerto_escucha;
    char* fresh_start;
    char* tiempo_aging;
    char* punto_montaje;
    int retardo_operacion;
    int retardo_acceso_bloque;

    if (argc != 2) {
        fprintf(stderr, "Uso: %s <archivo_config>\n", argv[0]);
        return EXIT_FAILURE;
    }
    char *archivo_config = argv[1];
    config = iniciar_config(archivo_config);

    logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));
    puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    fresh_start = config_get_string_value(config, "FRESH_START");
    punto_montaje = config_get_string_value(config, "PUNTO_MONTAJE");
    retardo_operacion = config_get_int_value(config, "RETARDO_OPERACION");
    retardo_acceso_bloque = config_get_int_value(config, "RETARDO_ACCESO_BLOQUE");

    log_trace(logger, config_get_string_value(config, "LOG_LEVEL"));
    log_debug(logger, "El puerto es: %s", puerto_escucha);
    log_debug(logger, "Fresh start: %s", fresh_start);
    log_debug(logger, "Punto de montaje: %s", punto_montaje);
    log_debug(logger, "Retardo operacion: %d", retardo_operacion);
    log_debug(logger, "Retardo acceso bloque: %d", retardo_acceso_bloque);

    
    int socket_escucha = iniciar_servidor(logger, puerto_escucha);
    if (socket_escucha==-1){
        log_error(logger, "No se pudo iniciar el STORAGE en el puerto %s", puerto_escucha);
        return EXIT_FAILURE;
    }
    log_debug(logger, "STORAGE iniciado en el puerto %s", puerto_escucha);

    // linea para crear la ruta storage con un superconfig de ejemplo
    // mkdir /home/utnso/storage && echo -e "FS_SIZE=4096\nBLOCK_SIZE=128" > /home/utnso/storage/superblock.config
    
    if (inicializar_storage(punto_montaje, fresh_start, logger, &block_size, &total_blocks)==-1){
        log_error(logger, "Fallo el montaje.");
        terminar_programa(socket_escucha, logger, config);
        return EXIT_FAILURE;
    }
    log_debug(logger, "Montaje inicializado correctamente.");

	while (1) {
        int* fd_cliente = esperar_cliente(logger, socket_escucha);
        if (fd_cliente != -1) {
            pthread_t thread;
            pthread_create(&thread, NULL, manejar_cliente, fd_cliente);
            pthread_detach(thread);
        } else{
            log_error(logger, "Error al aceptar worker");
        }
    }
    
    // Cierre del servidor (solo si el programa termina)
    terminar_programa(socket_escucha, logger, config);

    return 0;
}
