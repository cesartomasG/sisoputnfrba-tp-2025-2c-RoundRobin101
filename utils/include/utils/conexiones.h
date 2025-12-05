#ifndef CONEXIONES_H_
#define CONEXIONES_H_

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <netdb.h>
#include <netdb.h>
#include <string.h>
#include <commons/log.h>
#include <commons/collections/list.h>
#include "sockets.h"
#include "protocolo.h"

int crear_conexion(t_log* logger, char* ip, char* puerto);
int iniciar_servidor(t_log* logger, char* puerto);
int esperar_cliente(t_log* logger, int fd_escucha);
void enviar_tipo_cliente(t_log* logger, int fd_conexion, op_code_t tipo_cliente);

void send_valor_numerico(t_log* logger, int socket, op_code_t codigo, uint32_t valor);
void send_path(t_log* logger, int socket, char* path);
void send_pcb(t_log* logger, int socket, uint32_t query_id, char* path, uint32_t pc);

char* recv_path(t_log* logger, t_paquete* paquete);
uint32_t recv_valor_numerico(t_log* logger, t_paquete* paquete); 

void send_query_result(t_log* logger, int socket, char* result);
char* recv_query_result(t_log* logger, t_paquete* paquete);

typedef struct {
    uint32_t query_id;
    char* file;
    char* tag;
    uint32_t tamanio;
    void* contenido;
} t_read_response;

t_read_response* recv_read_response(t_log* logger, t_paquete* paquete);
void free_read_response(t_read_response* response);

void enviar_paquete(t_log* logger, t_paquete* paquete, int fd_conexion);
t_paquete* recibir_paquete(t_log* logger, int socket_cliente);

void liberar_conexion(t_log* logger, int fd_conexion);

#endif /* CONEXIONES_H_ */