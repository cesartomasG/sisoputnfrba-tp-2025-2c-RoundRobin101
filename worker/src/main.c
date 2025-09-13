#include "innit.h"


int main(int argc, char* argv[]) {
    int conexion;
	char* ip;
	char* puerto;

    t_log* logger;
	t_config* config;

	// Este valor entra por como argumento
    config = iniciar_config("worker.config");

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
	log_debug(logger, "Conexión al Master exitosa. IP: %s, Puerto: %s", ip, puerto);

    // Enviar el tipo de cliente
	enviar_tipo_cliente(logger, conexion, WORKER);
    

	t_paquete* paquete = recibir_paquete(logger, conexion);
	if (paquete == NULL) {
		log_error(logger, "No se pudo recibir el paquete inicial del Master. Desconectando.");
		liberar_conexion(logger, conexion);
		return -1;
	}

	if (paquete->codigo_operacion != PATH) {
		log_error(logger, "Tipo de paquete no válido. Se esperaba PATH. Desconectando.");
		eliminar_paquete(paquete);
		liberar_conexion(logger, conexion);
		return -1;
	}

	char* path = recv_path(logger, paquete); 
	log_debug(logger, "Path recibido: %s", path);
	free(path);
    eliminar_paquete(paquete);

	terminar_programa(conexion, logger, config);

    return 0;
}
