#include "innit.h"
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <limits.h>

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
	//Probablemente deberiamos gestionar errores en el envio, dsp vemos
	enviar_tipo_cliente(logger, conexion, QUERY_CONTROL); 

	log_info(logger, "## Solicitud de ejecución de Query: %s, prioridad: %d", path, prioridad);

	send_path(logger, conexion, path);

	send_valor_numerico(logger, conexion, PRIORIDAD, prioridad);

	//Lectura de archivo: “## Lectura realizada: Archivo <File:Tag>, contenido: <CONTENIDO>”
	//Finalización de la Query: “## Query Finalizada - <MOTIVO>”

	terminar_programa(conexion, logger, config);
    return EXIT_SUCCESS;
}