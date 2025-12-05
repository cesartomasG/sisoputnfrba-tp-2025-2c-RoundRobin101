#ifndef STORAGE_OPERATIONS_H
#define STORAGE_OPERATIONS_H

#include <utils/conexiones.h>

typedef int (*t_handler_func)(t_log* logger, int socket_cliente, t_paquete* paquete);

// Declaración externa del array
extern t_handler_func storage_handlers[];

// Externos de main.c
extern t_log* logger;
extern int block_size;
extern int total_blocks;
extern char* punto_montaje_global;
extern int retardo_operacion_global;
extern int retardo_acceso_bloque_global;

// Declaraciones de funciones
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