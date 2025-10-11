#ifndef INNIT_H_
#define INNIT_H_

#include<stdio.h>
#include<stdlib.h>
#include<commons/log.h>
#include<commons/string.h>
#include<commons/config.h>
#include<readline/readline.h>

#include <utils/conexiones.h>

t_log* iniciar_logger(char* level_str);
t_config* iniciar_config(char* archivo_config);
void terminar_programa(int conexion, t_log* logger, t_config* config);

#endif
