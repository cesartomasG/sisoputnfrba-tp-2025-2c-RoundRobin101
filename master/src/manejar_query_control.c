#include "manejar_query_control.h"

void manejar_query_control(t_log* logger, int fd_cliente) {
    log_debug(logger, "Se conectó un Query_Control. Asignando ID.");
    // Aquí la lógica para asignar un ID

    
    while(1) {
        t_paquete* paquete = recibir_paquete(logger, fd_cliente);
        if (paquete == NULL) {
            log_debug(logger, "Query_Control desconectado. Finalizando.");
            liberar_conexion(logger, fd_cliente);
            break;
        }

        switch (paquete->codigo_operacion) {
            case PATH:
                char* path = recv_path(logger, paquete); 
                log_info(logger, "Path recibido: %s", path);
                free(path);
                break;
            // Agrega más casos para otros tipos de mensajes
        }
        eliminar_paquete(paquete);
    }

}