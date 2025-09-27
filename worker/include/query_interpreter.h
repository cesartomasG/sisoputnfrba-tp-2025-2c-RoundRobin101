#ifndef QUERY_INTERPRETER_H_
#define QUERY_INTERPRETER_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <commons/log.h>
#include <commons/string.h>
#include <commons/config.h>
#include "instrucciones_query.h"
#include <utils/protocolo.h>

void realizar_query(t_log* logger, char* path_query, int query_id, int conexion_storage);
tipo_instruccion_t obtener_tipo_instruccion(const char* instruccion);
void realizar_instruccion(t_log* logger, tipo_instruccion_t instruccion, char* linea, int query_id, int conexion_storage);

#endif