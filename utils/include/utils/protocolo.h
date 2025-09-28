#ifndef PROTOCOLO_H_
#define PROTOCOLO_H_

#include <commons/collections/list.h>
#include <commons/log.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/socket.h>
#include <unistd.h>

typedef enum {
    INVALID = -1,
    QUERY_CONTROL = 1,
    WORKER = 2,
    BLOCK_SIZE = 3,
    PATH = 4,
    PCB = 5,
    // agregar nuevos tipos aquí
    // Códigos para operaciones entre Worker <-> Storage
    CREATE = 6,
    TRUNCATE = 7,
    WRITE = 8,
    READ = 9,
    READ_RESPONSE = 10, // Storage -> Worker respuesta con contenido
    TAG = 11,
    COMMIT = 12,
    FLUSH = 13,
    DELETE = 14,
    END = 15,
    OPERATION_OK = 16,
} op_code_t;

typedef struct {
    int size;
    void* stream;
} t_buffer;

typedef struct {
    op_code_t codigo_operacion;
    t_buffer* buffer;
} t_paquete;

// Funciones para manipulación del buffer (serializar y deserializar)
void buffer_add_uint32(t_buffer *buffer, int *offset, uint32_t data);
void buffer_add_uint8(t_buffer *buffer, int *offset, uint8_t data);
void buffer_add_string(t_buffer *buffer, int *offset, char *string);

// Funciones para leer del buffer (deserializar)
uint32_t buffer_read_uint32(t_buffer *buffer, int *offset);
char* buffer_read_string(t_buffer *buffer, int *offset);

t_buffer* buffer_create(int size_inicial); 
t_paquete* crear_paquete(op_code_t codigo, t_buffer* buffer);
void eliminar_paquete(t_paquete* paquete); // IMPORTANTE: también libera el buffer interno
void* serializar_paquete(t_log* logger, t_paquete* paquete, int* bytes) ;



#endif /* PROTOCOLO_H_ */