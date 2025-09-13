#include "manejar_worker.h"

void manejar_worker(t_log* logger, int fd_cliente) {
    log_debug(logger, "Se conectó un Worker.");

    // Aquí la lógica para recibir el ID del worker y enviarle paths
    char* path = "pathEjemplo.txt";
    send_path(logger, fd_cliente, path);

    /*
    while(1) {
        t_paquete* paquete = recibir_paquete(logger, fd_cliente);
        if (paquete == NULL) {
            log_debug(logger, "Worker desconectado. Finalizando.");
            liberar_conexion(logger, fd_cliente);
            break;
        }

        switch (paquete->codigo_operacion) {
            // Agrega más casos para otros tipos de mensajes
        }
        eliminar_paquete(paquete);
    }
    */
}