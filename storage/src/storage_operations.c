#include "storage_operations.h"

t_handler_func storage_handlers[] = {
    [CREATE]   = storage_handle_create,
    [TRUNCATE] = storage_handle_truncate,
    [WRITE]    = storage_handle_write,
    [READ]     = storage_handle_read,
    [TAG]      = storage_handle_tag,
    [COMMIT]   = storage_handle_commit,
    [FLUSH]    = storage_handle_flush,
    [DELETE]   = storage_handle_delete,
    [END]      = storage_handle_end
};

int storage_handle_create( t_log* logger, int socket_cliente, t_paquete* paquete) {
    char* nombre_archivo = recv_path(logger, paquete);
    log_info(logger, "Creando archivo: %s", nombre_archivo);
    // TODO: lógica de creación real
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);

    free(nombre_archivo);
    return 0;
}

int storage_handle_truncate( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de truncado
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}


int storage_handle_write( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de write
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_read( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de read
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_tag( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de tag
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_commit( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de commit
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_flush( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de flush
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_delete( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de delete
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_end( t_log* logger, int socket_cliente, t_paquete* paquete) {
    // TODO: lógica de end
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}
