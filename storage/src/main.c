#include "innit.h"

t_log* logger;

void manejar_cliente(void* arg) {
    int fd_cliente = (int) arg;
    
    log_debug(logger, "Se conectó un Worker. mostrando ID.");
    // Aquí la lógica para mostrar un ID

    send_valor_numerico(logger, fd_cliente, BLOCK_SIZE, 128); // Enviando un ID de ejemplo

/*
    while(1) {
        t_paquete* paquete = recibir_paquete(logger, fd_cliente);
        if (paquete == NULL) {
            log_debug(logger, "Worker desconectado. Finalizando.");
            liberar_conexion(logger, fd_cliente);
            break;
        }

        switch (paquete->codigo_operacion) {
            case 
            // Agrega más casos para otros tipos de mensajes
        }
        eliminar_paquete(paquete);
    }
    */
}

int main(void) {
	
    t_config* config;
    char* puerto_escucha;
    bool fresh_start;
    char* tiempo_aging;
    int punto_montaje;
    int retardo_operacion;
    int retardo_acceso_bloque;

    config = iniciar_config("storage.config");

    logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));
    puerto_escucha = config_get_string_value(config, "PUERTO_ESCUCHA");
    bool fresh_start = config_get_bool_value(config, "FRESH_START");
    punto_montaje = config_get_int_value(config, "PUNTO_MONTAJE");
    retardo_operacion = config_get_int_value(config, "RETARDO_OPERACION");
    retardo_acceso_bloque = config_get_int_value(config, "RETARDO_ACCESO_BLOQUE");

    log_trace(logger, config_get_string_value(config, "LOG_LEVEL"));
    log_debug(logger, "El puerto es: %s", puerto_escucha);
    log_debug(logger, "Fresh start: %s", fresh_start ? "true" : "false");
    log_debug(logger, "Punto de montaje: %d", punto_montaje);
    log_debug(logger, "Retardo operacion: %d", retardo_operacion);
    log_debug(logger, "Retardo acceso bloque: %d", retardo_acceso_bloque);

    int socket_escucha = iniciar_servidor(logger, puerto_escucha);
    if (socket_escucha==-1){
        log_error(logger, "No se pudo iniciar el STORAGE en el puerto %s", puerto_escucha);
        return -1;
    }

    log_debug(logger, "STORAGE iniciado en el puerto %s", puerto_escucha);

	while (1) {
        int fd_cliente = esperar_cliente(logger, socket_escucha);
        if (fd_cliente != -1) {
            pthread_t thread;
            pthread_create(&thread, NULL, (void*) manejar_cliente, (void*) fd_cliente);
            pthread_detach(thread);
        } else{
            log_error(logger, "Error al aceptar worker");
        }
    }
    
    // Cierre del servidor (solo si el programa termina)
    terminar_programa(socket_escucha, logger, config);

    return 0;
}
