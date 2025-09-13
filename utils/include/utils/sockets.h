#ifndef SOCKETS_H_
#define SOCKETS_H_

#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netdb.h>
#include <commons/log.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

int crear_socket(t_log* logger, int domain, int type, int protocol);
int conectar_socket(t_log* logger, int socket_fd, const struct sockaddr *address, socklen_t address_len);
int configurar_socket_reutilizable(t_log* logger, int socket_fd);
int enlazar_socket(t_log* logger, int socket_fd, const struct sockaddr *address, socklen_t address_len);
int escuchar_socket(t_log* logger, int socket_fd, int backlog);
int aceptar_socket(t_log* logger, int socket_fd, struct sockaddr *address, socklen_t *address_len);
int cerrar_socket(t_log* logger, int socket_fd);
int obtener_info_direccion(t_log* logger, const char *node, const char *service, struct addrinfo **result);

#endif /* SOCKETS_H_ */