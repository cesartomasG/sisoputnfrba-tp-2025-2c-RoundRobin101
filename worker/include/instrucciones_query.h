#ifndef INSTRUCCIONES_QUERY_H_
#define INSTRUCCIONES_QUERY_H_

#include "query_interpreter.h"

void instruccion_create(t_log* logger, char* nombre_file, char* tag);

void instruccion_truncate(t_log* logger, char* nombre_file, char* tag, int tamaño);

void instruccion_write(t_log* logger, char* nombre_file, char* tag, int direccion_base, char* contenido);

void instruccion_read(t_log* logger, char* nombre_file, char* tag, int direccion_base, int tamaño);

void instruccion_tag(t_log* logger, char* nombre_file_origen, char* tag_origen, char* nombre_file_destino, char* tag_destino);

void instruccion_commit(t_log* logger, char* nombre_file, char* tag);

void instruccion_flush(t_log* logger, char* nombre_file, char* tag);

void instruccion_delete(t_log* logger, char* nombre_file, char* tag);

void instruccion_end(t_log* logger);

#endif