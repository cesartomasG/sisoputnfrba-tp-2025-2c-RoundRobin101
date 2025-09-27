#ifndef INSTRUCCIONES_QUERY_H_
#define INSTRUCCIONES_QUERY_H_

#include "query_interpreter.h"

void instruccion_create(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage);

void instruccion_truncate(t_log* logger, char* nombre_file, char* tag, int tamaño, int query_id, int conexion_storage);

void instruccion_write(t_log* logger, char* nombre_file, char* tag, int direccion_base, char* contenido, int query_id, int conexion_storage);

void instruccion_read(t_log* logger, char* nombre_file, char* tag, int direccion_base, int tamaño, int query_id, int conexion_storage);

void instruccion_tag(t_log* logger, char* nombre_file_origen, char* tag_origen, char* nombre_file_destino, char* tag_destino, int query_id, int conexion_storage);

void instruccion_commit(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage);

void instruccion_flush(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage);

void instruccion_delete(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage);

void instruccion_end(t_log* logger, int query_id);

#endif