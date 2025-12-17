#include <utils/protocolo.h>
#include <string.h>

// Funciones para manipulación del buffer (serializar y deserializar)

void buffer_add_uint32(t_buffer *buffer, int *offset, uint32_t data) {
    buffer->stream = realloc(buffer->stream, *offset + sizeof(uint32_t));
    memcpy(buffer->stream + *offset, &data, sizeof(uint32_t));
    *offset += sizeof(uint32_t);
    if (*offset > buffer->size)
        buffer->size = *offset;
}

void buffer_add_uint8(t_buffer *buffer, int *offset, uint8_t data) {
    buffer->stream = realloc(buffer->stream, *offset + sizeof(uint8_t));
    memcpy(buffer->stream + *offset, &data, sizeof(uint8_t));
    *offset += sizeof(uint8_t);
    if (*offset > buffer->size)
        buffer->size = *offset;
}

void buffer_add_string(t_buffer *buffer, int *offset, char *string) {
    uint32_t length = strlen(string) + 1; // incluye '\0'
    buffer_add_uint32(buffer, offset, length);
    buffer->stream = realloc(buffer->stream, *offset + length);
    memcpy(buffer->stream + *offset, string, length);
    *offset += length;
    if (*offset > buffer->size)
        buffer->size = *offset;
}


// Funciones para leer del buffer (deserializar)

uint32_t buffer_read_uint32(t_buffer *buffer, int *offset) {
    uint32_t data;
    memcpy(&data, buffer->stream + *offset, sizeof(uint32_t));
    *offset += sizeof(uint32_t);
    return data;
}

char* buffer_read_string(t_buffer *buffer, int *offset) {
    uint32_t length = buffer_read_uint32(buffer, offset);
    char *string = malloc(length);
    memcpy(string, buffer->stream + *offset, length);
    *offset += length;
    return string;
}


// --- CREACIÓN Y DESTRUCCIÓN ---

t_buffer* buffer_create(int size_inicial) {
    t_buffer* buffer = malloc(sizeof(t_buffer));
    buffer->stream = malloc(size_inicial);
    buffer->size = 0;          // inicialmente vacío
    return buffer;
}

t_paquete* crear_paquete(op_code_t codigo, t_buffer* buffer) {
    t_paquete* paquete = malloc(sizeof(t_paquete));
    paquete->codigo_operacion = codigo;
    paquete->buffer = buffer; 
    return paquete;
}
// agregar_a_paquete no es necesario porque el buffer tiene un offset dinamico

void eliminar_paquete(t_paquete* paquete) {
    if (paquete == NULL) {
        return; // No hay nada que liberar
    }
    free(paquete->buffer->stream);
    free(paquete->buffer);
    free(paquete);

}

// --- ENVÍO Y RECEPCIÓN ---
void* serializar_paquete(t_log* logger, t_paquete* paquete, int* bytes) {
    *bytes = sizeof(uint32_t)   // op_code
           + sizeof(uint32_t)   // tamaño del buffer
           + paquete->buffer->size;

    log_trace(logger, "Serializando paquete op_code=%d con %d bytes de buffer",
              paquete->codigo_operacion, paquete->buffer->size);

    void* stream = malloc(*bytes);
    int desplazamiento = 0;

    memcpy((char*)stream + desplazamiento, &(paquete->codigo_operacion), sizeof(uint32_t));
    desplazamiento += sizeof(uint32_t);

    memcpy((char*)stream + desplazamiento, &(paquete->buffer->size), sizeof(uint32_t));
    desplazamiento += sizeof(uint32_t);

    memcpy((char*)stream + desplazamiento, paquete->buffer->stream, paquete->buffer->size);

    return stream;
}

// Identificar operación
op_code_t identificar_operacion(const char* str) {
    if (strcmp(str, "CREATE") == 0) return CREATE;
    if (strcmp(str, "TRUNCATE") == 0) return TRUNCATE;
    if (strcmp(str, "WRITE") == 0) return WRITE;
    if (strcmp(str, "READ") == 0) return READ;
    if (strcmp(str, "TAG") == 0) return TAG;
    if (strcmp(str, "COMMIT") == 0) return COMMIT;
    if (strcmp(str, "FLUSH") == 0) return FLUSH;
    if (strcmp(str, "DELETE") == 0) return DELETE;
    if (strcmp(str, "END") == 0) return END;
    return INVALID;
}

const char* operacion_to_string(op_code_t tipo) {
    switch(tipo) {
        case CREATE:    return "CREATE";
        case TRUNCATE:  return "TRUNCATE";
        case WRITE:     return "WRITE";
        case READ:      return "READ";
        case TAG:       return "TAG";
        case COMMIT:    return "COMMIT";
        case FLUSH:     return "FLUSH";
        case DELETE:    return "DELETE";
        case END:       return "END";
        default:        return "INVALID";
    }
}

const char* storage_error_to_string(op_code_t error_code){

    switch (error_code) {
        case FILE_NO_ENCONTRADO:
            return "File inexistente";
        case FILE_EXISTENTE:
            return "File ya existe";
        case TAG_EXISTENTE:
            return "Tag ya existe";
        case ESPACIO_INSUFICIENTE:
            return "Espacio insuficiente en Storage";
        case ESCRITURA_NO_PERMITIDA:
            return "Escritura no permitida (File:Tag COMMITED)";
        case LIMITE_EXCEDIDO:
            return "Lectura/escritura fuera de límite del File:Tag";
        case PATH_NO_ENCONTRADO:
            return "Path de Query no encontrado";
        default:
            return "Error desconocido del Storage";
    }

}