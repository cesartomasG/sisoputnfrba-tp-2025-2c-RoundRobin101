#include <utils/conexiones.h>
#ifndef STORAGE_OPERATIONS_H
#define STORAGE_OPERATIONS_H

// Firma de los handlers

typedef int (*t_handler_func)(t_log* logger, int socket_cliente, t_paquete* paquete);

t_handler_func storage_handlers[10] = {
    [CREATE]        = storage_handle_create,
    [TRUNCATE]      = storage_handle_truncate,
    [WRITE]         = storage_handle_write,
    [READ]          = storage_handle_read,
    [TAG]           = storage_handle_tag,
    [COMMIT]        = storage_handle_commit,
    [FLUSH]         = storage_handle_flush,
    [DELETE]        = storage_handle_delete,
    [END]           = storage_handle_end,
};

int storage_handle_create(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_truncate(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_write(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_read(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_tag(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_commit(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_flush(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_delete(t_log* logger, int socket_cliente, t_paquete* paquete);
int storage_handle_end(t_log* logger, int socket_cliente, t_paquete* paquete);

#endif