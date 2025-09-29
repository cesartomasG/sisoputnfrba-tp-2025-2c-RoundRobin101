#ifndef QUERY_INTERPRETER_H_
#define QUERY_INTERPRETER_H_

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <commons/log.h>
#include <commons/string.h>
#include <commons/config.h>
#include <utils/protocolo.h>
#include <utils/conexiones.h>

void realizar_query(t_log* logger, char* path_query, int query_id, int conexion_storage);
void realizar_instruccion(t_log* logger, op_code_t op, char* linea, int query_id, int conexion_storage);
op_code_t str_to_op(const char* instruccion);
const char* op_to_str(op_code_t op);

#endif