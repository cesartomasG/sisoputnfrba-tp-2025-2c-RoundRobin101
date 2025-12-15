#include <utils/sockets.h>

int crear_socket(t_log* logger, int domain, int type, int protocol) {
    log_trace(logger, "Creando socket (domain=%d, type=%d, protocol=%d)", domain, type, protocol);
    int sockfd = socket(domain, type, protocol);
    if (sockfd == -1) {
        log_error(logger, "Error en socket: %s", strerror(errno));
        return -1;
    }
    log_debug(logger, "Socket creado con éxito, descriptor: %d", sockfd);
    return sockfd;
}

int conectar_socket(t_log* logger, int socket_fd, const struct sockaddr *address, socklen_t address_len) {
    log_trace(logger, "Conectando socket %d", socket_fd);
    int err = connect(socket_fd, address, address_len);
    if (err == -1) {
        log_error(logger, "Error en connect: %s", strerror(errno));
        return -1;
    }
    log_debug(logger, "Conexión exitosa, socket: %d", socket_fd);
    return 0;
}

int configurar_socket_reutilizable(t_log* logger, int socket_fd) {
    log_trace(logger, "Configurando socket %d como reutilizable (SO_REUSEPORT)", socket_fd);
    int err = setsockopt(socket_fd, SOL_SOCKET, SO_REUSEPORT, &(int){1}, sizeof(int));
    if (err == -1) {
        log_error(logger, "Error al configurar SO_REUSEPORT: %s", strerror(errno));
        return -1;
    }
    return 0;
}

int enlazar_socket(t_log* logger, int socket_fd, const struct sockaddr *address, socklen_t address_len) {
    log_trace(logger, "Enlazando socket %d", socket_fd);
    int err = bind(socket_fd, address, address_len);
    if (err == -1) {
        log_error(logger, "Error en bind: %s", strerror(errno));
        return -1;
    }
    return 0;
}

int escuchar_socket(t_log* logger, int socket_fd, int backlog) {
    log_trace(logger, "Escuchando en socket %d con backlog=%d", socket_fd, backlog);
    int err = listen(socket_fd, backlog);
    if (err == -1) {
        log_error(logger, "Error en listen: %s", strerror(errno));
        return -1;
    }
    return 0;
}

int aceptar_socket(t_log* logger, int socket_fd, struct sockaddr *address, socklen_t *address_len) {
    /*
    if (!address || !address_len) {
        log_warning(logger, "accept: address o address_len es NULL");
        return -1;
    }
    */

    log_trace(logger, "Aceptando conexión entrante en socket %d", socket_fd);
    int fd_conexion = accept(socket_fd, address, address_len);

    if (fd_conexion == -1) {
        // EINVAL, EBADF = socket cerrado/shutdown (esperado al terminar)
        // EINTR = interrumpido por señal (también esperado)
        if (errno != EINVAL && errno != EBADF && errno != EINTR) {
            log_error(logger, "Error en accept: %s", strerror(errno));
        }
        return -1;
    }

    log_debug(logger, "Cliente aceptado correctamente, fd: %d", fd_conexion);
    return fd_conexion;
}

int cerrar_socket(t_log* logger, int socket_fd) {
    log_trace(logger, "Cerrando socket %d", socket_fd);
    int err = close(socket_fd);
    if (err == -1) {
        log_error(logger, "Error en close: %s", strerror(errno));
        return -1;
    }
    return 0;
}

int obtener_info_direccion(t_log* logger, const char *node, const char *service, struct addrinfo **result) {
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = node ? 0 : AI_PASSIVE;
    log_trace(logger, "Configurando hints para getaddrinfo (node=%s, service=%s)", node ? node : "NULL", service);

    int err = getaddrinfo(node, service, &hints, result);
    if (err != 0) {
        log_error(logger, "Error en getaddrinfo: %s", gai_strerror(err));
        return -1;
    }

    log_debug(logger, "Información de dirección obtenida con éxito");
    return 0;
}
