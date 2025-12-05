#include "innit.h"
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <string.h>

int main(int argc, char *argv[]) {
    if (argc != 4) {
        fprintf(stderr, "Uso: %s <archivo_config> <archivo_query> <prioridad>\n", argv[0]);
        return EXIT_FAILURE;
    }

int conexion;
char* ip;
char* puerto;

t_log* logger;
t_config* config;

char *archivo_config = argv[1];
    config = iniciar_config(archivo_config);

// path es el archivo query
    char *path  = argv[2];

// Convertir la prioridad a int
    char *endptr;
    errno = 0;
    long prioridad_long = strtol(argv[3], &endptr, 10);
int prioridad = (int) prioridad_long;

    if (errno != 0 || *endptr != '\0') {
        fprintf(stderr, "Error: la prioridad debe ser un número entero válido.\n");
        return EXIT_FAILURE;
    }

    if (prioridad_long < INT_MIN || prioridad_long > INT_MAX) {
        fprintf(stderr, "Error: la prioridad está fuera del rango de int.\n");
        return EXIT_FAILURE;
    }
    
    logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));
puerto = config_get_string_value(config, "PUERTO_MASTER");
ip = config_get_string_value(config, "IP_MASTER");
// Loggeamos el valor de config
log_trace(logger, "%s", config_get_string_value(config, "LOG_LEVEL"));
log_debug(logger, "El puerto es: %s", puerto);
log_debug(logger, "La IP es: %s", ip);

conexion = crear_conexion(logger, ip, puerto); //conexion al master

if (conexion == -1) {
log_error(logger, "No se pudo conectar al master %s:%s", ip, puerto);
return EXIT_FAILURE;
}
log_info(logger, "## Conexión al Master exitosa. IP: %s, Puerto: %s", ip, puerto);

// Enviar el tipo de cliente
enviar_tipo_cliente(logger, conexion, QUERY_CONTROL); 

log_info(logger, "## Solicitud de ejecución de Query: %s, prioridad: %d", path, prioridad);

send_path(logger, conexion, path);

send_valor_numerico(logger, conexion, PRIORIDAD, prioridad);

// Recibir respuestas del master
bool query_finalizada = false;
char* resultado_final = NULL;

while (!query_finalizada) {
t_paquete* paquete = recibir_paquete(logger, conexion);

if (paquete == NULL) {
log_error(logger, "Error: Conexión perdida con el Master");
terminar_programa(conexion, logger, config);
return EXIT_FAILURE;
}

if (paquete->codigo_operacion == READ_RESPONSE) {
// Recibir información de lectura
t_read_response* read_resp = recv_read_response(logger, paquete);

    if (read_resp != NULL) {
        // Convertir contenido a string (asumiendo que es texto)
        char* contenido_str = malloc(read_resp->tamanio + 1);
        memcpy(contenido_str, read_resp->contenido, read_resp->tamanio);
        contenido_str[read_resp->tamanio] = '\0';

        log_info(logger, "## Lectura realizada: File %s:%s, contenido: %s", 
                read_resp->file, read_resp->tag, contenido_str);

        free(contenido_str);
        free_read_response(read_resp);
    }

    eliminar_paquete(paquete);  
} 
else if (paquete->codigo_operacion == QUERY_RESULT) {
    // Recibir resultado final
        resultado_final = recv_query_result(logger, paquete);
        query_finalizada = true;
        eliminar_paquete(paquete);
    }
    else {
        log_warning(logger, "Código de operación inesperado: %d", paquete->codigo_operacion);
        eliminar_paquete(paquete);
    }
}

// Logear finalización de query
if (resultado_final != NULL) {
    if(strcmp(resultado_final, "Query finalizada exitosamente") == 0){
        log_info(logger, "## Query Finalizada - %s", resultado_final);
        free(resultado_final);
    } else{
        log_error(logger, "## Query Finalizada con error - %s", resultado_final);
        free(resultado_final);
    }
} else {
log_info(logger, "## Query Finalizada - Sin resultado");
}

terminar_programa(conexion, logger, config);
    return EXIT_SUCCESS;
}
