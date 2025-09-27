#ifndef PROTOCOLO_H_
#define PROTOCOLO_H_

#include <commons/collections/list.h>
#include <commons/log.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/socket.h>
#include <unistd.h>

typedef enum {
    QUERY_CONTROL = 1,
    WORKER = 2,
    BLOCK_SIZE = 3,
    PATH = 4,
    PCB = 5,
    // agregar nuevos tipos aquí
    // Códigos para operaciones entre Worker <-> Storage
    CREATE_FILE = 6,
    TRUNCATE_FILE = 7,
    WRITE_FILE = 8,
    READ_FILE = 9,
    TAG_FILE = 10,
    COMMIT_FILE = 11,
    FLUSH_FILE = 12,
    DELETE_FILE = 13,
    READ_RESPONSE = 14, // Storage -> Worker respuesta con contenido
    OPERATION_OK = 15,
} op_code_t;

// Instrucciones de las queries
typedef enum {
    CREATE,
    TRUNCATE,
    WRITE,
    READ,
    TAG,
    COMMIT,
    FLUSH,
    DELETE,
    END,
    INVALID
} tipo_instruccion_t;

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