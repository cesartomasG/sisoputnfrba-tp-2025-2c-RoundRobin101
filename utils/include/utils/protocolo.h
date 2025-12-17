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
    PRIORIDAD = 5,
    PCB = 6,
    QUERY_RESULT = 7,
    // Códigos para operaciones entre Worker <-> Storage
    CREATE = 8,
    TRUNCATE = 9,
    WRITE = 10,
    READ = 11,
    READ_RESPONSE = 12, // Storage -> Worker respuesta con contenido
    TAG = 13,
    COMMIT = 14,
    FLUSH = 15,
    DELETE = 16,
    END = 17,
    OPERATION_OK = 18,
    DESALOJAR_QUERY = 19,
    OPERATION_ERROR = 20,
    LIMITE_EXCEDIDO = 21,    // Lectura/Escritura fuera del limite
    FILE_NO_ENCONTRADO = 22,
    FILE_EXISTENTE = 23,
    TAG_EXISTENTE = 27,
    ESPACIO_INSUFICIENTE = 24,
    ESCRITURA_NO_PERMITIDA = 25,
    PATH_NO_ENCONTRADO = 26
} op_code_t;

typedef struct {
    int size;
    void* stream;
} t_buffer;

typedef struct {
    op_code_t codigo_operacion;
    t_buffer* buffer;
} t_paquete;

// Identificar operación
op_code_t identificar_operacion(const char* str_instruccion);
const char* operacion_to_string(op_code_t tipo);
const char* storage_error_to_string(op_code_t error_code);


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