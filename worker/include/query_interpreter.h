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
#include "worker.h"
#include "memoria_interna.h"
#include <utils/conexiones.h>
#include <utils/protocolo.h>

// Declaracion adelantada
typedef struct t_estado_compartido t_estado_compartido;

// Estructura de instruccion parseada
typedef struct {
    op_code_t tipo;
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
    op_code_t codigo_error;
    t_log* logger;
    t_memoria_interna* memoria;
    int fd_master;
    int fd_storage;
    t_estado_compartido* estado;
} t_contexto_query;

// ==================== PARSEO DE INSTRUCCIONES ====================
t_instruccion* parsear_instruccion(char* linea);

// ==================== SERIALIZACION DE INSTRUCCIONES ====================
t_buffer* serializar_instruccion(t_instruccion* inst, uint32_t query_id);
uint32_t calcular_tamanio_instruccion(t_instruccion* inst);

// ==================== ENVIO DE INSTRUCCIONES ====================
op_code_t enviar_instruccion_storage(t_log* logger, t_instruccion* inst, uint32_t query_id, int conexion_storage);

// ==================== DESTRUCCION DE INSTRUCCIONES ====================
void instruccion_destruir(t_instruccion* inst);

// ==================== CONTEXTO DE QUERY ====================
t_contexto_query* query_crear_contexto(uint32_t query_id, char* path_query, uint32_t pc, t_log* logger, t_memoria_interna* memoria, int fd_master, int fd_storage, t_estado_compartido* estado);
bool query_cargar_instrucciones(t_contexto_query* contexto);
void query_destruir_contexto(t_contexto_query* contexto);

// ==================== EJECUCIÓN Y DESALOJO DE QUERY ====================
void query_ejecutar(t_contexto_query* contexto);
uint32_t query_desalojar(t_contexto_query* contexto);

// ==================== EJECUCIÓN DE INSTRUCCIONES ====================
bool ejecutar_create(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_truncate(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_write(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_read(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_tag(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_commit(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_flush(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_flush_file_tag(t_contexto_query* ctx, char* file, char* tag);
bool ejecutar_delete(t_contexto_query* ctx, t_instruccion* inst);
bool ejecutar_end(t_contexto_query* ctx, t_instruccion* inst);

// ==================== COMUNICACION CON MODULO MASTER ====================
void enviar_lectura_master(int fd_master, uint32_t query_id, char* file, char* tag, void* contenido, uint32_t tamanio, t_log* logger);

// ==================== COMUNICACIÓN CON MÓDULO STORAGE ====================
bool enviar_write_bloque_storage(t_log* logger, int fd_storage, uint32_t query_id, char* file, char* tag, uint32_t numero_bloque, uint32_t tamanio, void* contenido);
const char* storage_error_to_string(op_code_t error_code);

#endif