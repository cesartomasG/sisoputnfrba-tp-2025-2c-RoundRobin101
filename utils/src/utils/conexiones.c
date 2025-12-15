#include <utils/conexiones.h>
#include <string.h>

// API pública

int crear_conexion(t_log* logger, char* ip, char* puerto) {
    log_trace(logger, "Creando conexión al servidor %s:%s", ip, puerto);

    struct addrinfo* server_info;
    if (obtener_info_direccion(logger, ip, puerto, &server_info)<0) {
        freeaddrinfo(server_info);
        return -1;
    }

    int fd_conexion = crear_socket(logger, server_info->ai_family, server_info->ai_socktype, server_info->ai_protocol);

    if (conectar_socket(logger, fd_conexion, server_info->ai_addr, server_info->ai_addrlen) < 0) {
        freeaddrinfo(server_info);
        return -1;
    }

    freeaddrinfo(server_info);
    log_trace(logger, "Conexión establecida (fd=%d)", fd_conexion);

    return fd_conexion;
}


int iniciar_servidor(t_log* logger, char* puerto) {
    log_trace(logger, "Iniciando servidor en puerto %s", puerto);

    struct addrinfo* servinfo;
    if (obtener_info_direccion(logger, NULL, puerto, &servinfo)==-1) {
        log_error(logger, "Error al obtener información de dirección");
        return -1;
    }

    int fd_escucha = crear_socket(logger,
                                  servinfo->ai_family,
                                  servinfo->ai_socktype,
                                  servinfo->ai_protocol);
    if (fd_escucha == -1) {
        log_error(logger, "Error al crear socket de escucha");
        freeaddrinfo(servinfo);
        return -1;
    }

    if (configurar_socket_reutilizable(logger, fd_escucha) == -1) {
        log_error(logger, "Error al configurar socket como reutilizable");
        close(fd_escucha);
        freeaddrinfo(servinfo);
        return -1;
    }

    if (enlazar_socket(logger, fd_escucha, servinfo->ai_addr, servinfo->ai_addrlen) == -1) {
        log_error(logger, "Error al enlazar socket");
        close(fd_escucha);
        freeaddrinfo(servinfo);
        return -1;
    }

    if (escuchar_socket(logger, fd_escucha, SOMAXCONN) == -1) {
        log_error(logger, "Error al poner socket en modo escucha");
        close(fd_escucha);
        freeaddrinfo(servinfo);
        return -1;
    }

    freeaddrinfo(servinfo);
    log_trace(logger, "Servidor escuchando en fd=%d", fd_escucha);
    return fd_escucha;
}


int esperar_cliente(t_log* logger, int fd_escucha) {
    log_trace(logger, "Esperando cliente en fd=%d", fd_escucha);

    int fd_conexion = aceptar_socket(logger, fd_escucha, NULL, NULL);

    if (fd_conexion >= 0) {
        log_debug(logger, "Se conectó un cliente (fd=%d)", fd_conexion);
    } else if (errno != EINVAL && errno != EBADF && errno != EINTR) {
        // Solo warning si es un error real, no shutdown
        log_warning(logger, "Falló la aceptación de cliente");
    }

    return fd_conexion;
}

// Envio y recepcion de datos

void enviar_tipo_cliente(t_log* logger, int fd_conexion, op_code_t tipo_cliente) {
    log_trace(logger, "Enviando tipo de cliente: %d", tipo_cliente);

    // Creamos un buffer con un solo byte para que el size no sea 0
    t_buffer* buffer = buffer_create(sizeof(uint8_t));
    uint8_t dummy_byte = 1; 
    int offset = 0;
    buffer_add_uint8(buffer, &offset, dummy_byte);

    t_paquete* paquete = crear_paquete(tipo_cliente, buffer);
    enviar_paquete(logger, paquete, fd_conexion);
    eliminar_paquete(paquete);
}

void send_valor_numerico(t_log* logger, int socket, op_code_t codigo, uint32_t valor) {
    log_trace(logger, "Enviando valor numerico %u con op_code=%d por fd=%d", valor, codigo, socket);

    int offset = 0;
    t_buffer* buffer = buffer_create(sizeof(uint32_t));
    buffer_add_uint32(buffer, &offset, valor);

    t_paquete* paquete = crear_paquete(codigo, buffer);
    enviar_paquete(logger, paquete, socket);
    eliminar_paquete(paquete);
}


uint32_t recv_valor_numerico(t_log* logger, t_paquete* paquete) {
    
    int offset = 0;
    uint32_t valor = buffer_read_uint32(paquete->buffer, &offset);
    log_debug(logger, "Valor numerico recibido: %u", valor);

    return valor;
}

void send_path(t_log* logger, int socket, char* path) {
    log_trace(logger, "Enviando path: %s", path);

    t_buffer* buffer = buffer_create(sizeof(uint32_t) + strlen(path) + 1);
    int offset = 0;
    buffer_add_string(buffer, &offset, path);

    t_paquete* paquete = crear_paquete(PATH, buffer);
    enviar_paquete(logger, paquete, socket);
    eliminar_paquete(paquete);
}

void send_pcb(t_log* logger, int socket, uint32_t query_id, char* path, uint32_t pc) {
    log_trace(logger, "Enviando PCB: query_id=%u, path=%s, pc=%u", query_id, path, pc);

    // Calcular tamaño del buffer: query_id + (length + string) + pc
    int buffer_size = sizeof(uint32_t) + sizeof(uint32_t) + strlen(path) + 1 + sizeof(uint32_t);
    t_buffer* buffer = buffer_create(buffer_size);
    
    int offset = 0;
    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_string(buffer, &offset, path);
    buffer_add_uint32(buffer, &offset, pc);

    t_paquete* paquete = crear_paquete(PCB, buffer);
    enviar_paquete(logger, paquete, socket);
    eliminar_paquete(paquete);
}

char* recv_path(t_log* logger, t_paquete* paquete) {
    if (paquete->codigo_operacion != PATH) {
        log_error(logger, "Se esperaba PATH pero llegó %d", paquete->codigo_operacion);
        return NULL;
    }

    int offset = 0;
    char* path = buffer_read_string(paquete->buffer, &offset); 
    log_trace(logger, "Path recibido: %s", path);

    return path;
}

void send_query_result(t_log* logger, int socket, char* result) {
    log_trace(logger, "Enviando query result: %s", result);

    t_buffer* buffer = buffer_create(sizeof(uint32_t) + strlen(result) + 1);
    int offset = 0;
    buffer_add_string(buffer, &offset, result);

    t_paquete* paquete = crear_paquete(QUERY_RESULT, buffer);
    enviar_paquete(logger, paquete, socket);
    eliminar_paquete(paquete);
}

char* recv_query_result(t_log* logger, t_paquete* paquete) {
    if (paquete->codigo_operacion != QUERY_RESULT) {
        log_error(logger, "Se esperaba QUERY_RESULT pero llegó %d", paquete->codigo_operacion);
        return NULL;
    }

    int offset = 0;
    char* resultado = buffer_read_string(paquete->buffer, &offset); 
    log_trace(logger, "Result recibido: %s", resultado);

    return resultado;
}

t_read_response* recv_read_response(t_log* logger, t_paquete* paquete) {
    if (paquete->codigo_operacion != READ_RESPONSE) {
        log_error(logger, "Se esperaba READ_RESPONSE pero llegó %d", paquete->codigo_operacion);
        return NULL;
    }

    t_read_response* response = malloc(sizeof(t_read_response));
    int offset = 0;
    
    // Deserializar query_id, file, tag, tamanio, contenido
    response->query_id = buffer_read_uint32(paquete->buffer, &offset);
    response->file = buffer_read_string(paquete->buffer, &offset);
    response->tag = buffer_read_string(paquete->buffer, &offset);
    response->tamanio = buffer_read_uint32(paquete->buffer, &offset);
    
    // Leer el contenido (bytes)
    response->contenido = malloc(response->tamanio);
    memcpy(response->contenido, paquete->buffer->stream + offset, response->tamanio);
    offset += response->tamanio;
    
    log_trace(logger, "READ_RESPONSE recibido: query_id=%u, file=%s, tag=%s, tamanio=%u", 
              response->query_id, response->file, response->tag, response->tamanio);

    return response;
}

void free_read_response(t_read_response* response) {
    if (response == NULL) return;
    
    free(response->file);
    free(response->tag);
    free(response->contenido);
    free(response);
}

void enviar_paquete(t_log* logger, t_paquete* paquete, int fd_conexion) {
    int bytes;
    void* a_enviar = serializar_paquete(logger, paquete, &bytes);

    log_trace(logger, "Enviando paquete op_code=%d, size=%d, fd=%d",
              paquete->codigo_operacion, paquete->buffer->size, fd_conexion);

    if (send(fd_conexion, a_enviar, bytes, 0) <= 0) {
        log_error(logger, "Error al enviar paquete");
    }
    free(a_enviar);
}

t_paquete* recibir_paquete(t_log* logger, int socket_cliente) {
    int cod_op, size;
    ssize_t recibido;

    recibido = recv(socket_cliente, &cod_op, sizeof(int), MSG_WAITALL);
    if (recibido == 0) {
        log_trace(logger, "El cliente se ha desconectado (fd=%d)", socket_cliente);
        return NULL;
    }
    
    if (recibido < 0) {
        log_error(logger, "Error al recibir código de operación");
        return NULL;
    }

    recibido = recv(socket_cliente, &size, sizeof(int), MSG_WAITALL);
    if (recibido <= 0) {
        log_error(logger, "Error al recibir tamaño del buffer");
        return NULL;
    }

    log_trace(logger, "Recibiendo paquete op_code=%d, buffer=%d bytes", cod_op, size);

    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = cod_op;
    paquete->buffer = malloc(sizeof(t_buffer));
    paquete->buffer->size = size;
    paquete->buffer->stream = malloc(size);

    recibido = recv(socket_cliente, paquete->buffer->stream, size, MSG_WAITALL);
    if (recibido <= 0) { 
        log_error(logger, "Error al recibir buffer del paquete");
        return NULL;
    }

    log_trace(logger, "Paquete recibido correctamente (op_code=%d, size=%d)", paquete->codigo_operacion, paquete->buffer->size);

    return paquete;
}

void liberar_conexion(t_log* logger, int fd_conexion) {
    log_trace(logger, "Liberando conexión fd=%d", fd_conexion);
    cerrar_socket(logger, fd_conexion);
}
