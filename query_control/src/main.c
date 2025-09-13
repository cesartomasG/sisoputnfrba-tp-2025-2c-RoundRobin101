#include "innit.h"

// funciones basicas desarrolladas en innit.c, algunas son inutiles vienen del tp0, las vamos a ir adaptando

int main(int argc, char* argv[]) {
	int conexion;
	char* ip;
	char* puerto;

	t_log* logger;
	t_config* config;

	// Este valor entra por como argumento
    config = iniciar_config("query_control.config");

	// Lee el path como argumento
	char* path = "pathEjemplo.txt";

	// Lee la prioridad como argumento
	int prioridad;
    
    logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));
	puerto = config_get_string_value(config, "PUERTO_MASTER");
	ip = config_get_string_value(config, "IP_MASTER");
	// Loggeamos el valor de config
	log_trace(logger, config_get_string_value(config, "LOG_LEVEL"));
	log_debug(logger, "El puerto es: %s", puerto);
	log_debug(logger, "La IP es: %s", ip);

	conexion = crear_conexion(logger, ip, puerto); //conexion al master

	if (conexion == -1) {
		log_error(logger, "No se pudo conectar al master %s:%s", ip, puerto);
		return -1;
	}
	log_info(logger, "## Conexión al Master exitosa. IP: %s, Puerto: %s", ip, puerto);

	// Enviar el tipo de cliente
	//Probablemente deberiamos gestionar errores en el envio, dsp vemos
	enviar_tipo_cliente(logger, conexion, QUERY_CONTROL); 

	send_path(logger, conexion, path);

	

	terminar_programa(conexion, logger, config);
    return 0;
}

//envio path