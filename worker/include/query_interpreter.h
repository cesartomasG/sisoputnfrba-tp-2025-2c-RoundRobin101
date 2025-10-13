#ifndef QUERY_INTERPRETER_H_
#define QUERY_INTERPRETER_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <commons/log.h>
#include <commons/string.h>
#include <commons/collections/list.h>
#include <commons/config.h>
#include "memoria_interna.h"
#include <utils/conexiones.h>
#include <utils/protocolo.h>

// Tipo de instrucciones del Worker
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
} t_tipo_instruccion;

// Estructura de instruccion parseada
typedef struct {
    t_tipo_instruccion tipo;
    char* file_origen;
    char* tag_origen;
    char* file_destino;
    char* tag_destino;
    uint32_t direccion_base;
    uint32_t tamanio;
    char* contenido;
} t_instruccion;

// Estructura del contexto de ejecución de una Query
typedef struct {
    uint32_t query_id;
    char* path_query;
    uint32_t pc;
    t_list* instrucciones;
    bool finalizada;
    bool desalojada;
    t_log* logger;
    t_memoria_interna* memoria;
    int fd_master;
    int fd_storage;
} t_contexto_query;

void realizar_query(t_log* logger, char* path_query, int query_id, int conexion_storage);
void realizar_instruccion(t_log* logger, op_code_t op, char* linea, int query_id, int conexion_storage);
op_code_t identificar_tipo_instruccion(const char* instruccion);
const char* tipo_instruccion_to_string(op_code_t op);

#endif