#include "innit.h"
#include "query_interpreter.h"


int main(int argc, char* argv[]) {
    int conexion_storage;
	int conexion_master;
	char* ip_master;
	char* ip_storage;
	char* puerto_storage;
	char* puerto_master;

    t_log* logger;
	t_config* config;

	//Verificar cantidad de argumentos
	char* config_path;
	int id_worker;
	if (argc != 3) {
		printf("Error al inicializar: faltan argumentos (~ ./bin/worker [archivo_config] [ID Worker]).\n");
		config_path = "worker.config";
		id_worker = 1;
		printf("Se usarán valores por defecto \"%s\" y \"%d\".\n", config_path, id_worker);

	}else{
		config_path = argv[1];
		id_worker = atoi(argv[2]);
	}
	


	// Inicializar config y logger
    config = iniciar_config(config_path);
    logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));

	ip_master = config_get_string_value(config, "IP_MASTER");
	puerto_master = config_get_string_value(config, "PUERTO_MASTER");
	ip_storage = config_get_string_value(config, "IP_STORAGE");
	puerto_storage = config_get_string_value(config, "PUERTO_STORAGE");

	// Loggeamos el valor de config
	log_trace(logger, "%s", config_get_string_value(config, "LOG_LEVEL"));
	log_debug(logger, "El puerto es: %s", puerto_master);
	log_debug(logger, "La IP es: %s", ip_master);

	// despues lo hilamos y lo implementamos mejor


	// Conexión con storage y master
	
	// storage ---------

	conexion_storage = crear_conexion(logger, ip_storage, puerto_storage); //conexion al storage

	if (conexion_storage == -1) {
		log_error(logger, "No se pudo conectar al storage %s:%s", ip_storage, puerto_storage);
		return -1;
	}
	log_debug(logger, "Conexión al Storage exitosa. IP Storage: %s, Puerto Storage: %s", ip_storage, puerto_storage);

	t_paquete* paquete_storage = recibir_paquete(logger, conexion_storage);
	
	uint32_t valor = recv_valor_numerico(logger, paquete_storage);
	log_debug(logger, "Valor de bloque recibido: %u", valor);

	
        if (paquete_storage == NULL) {
            log_debug(logger, "Worker desconectado. Finalizando.");
            liberar_conexion(logger, conexion_storage);
			return -1;
        }

        switch (paquete_storage->codigo_operacion) {
            case PATH:
                char* path = recv_path(logger, paquete_storage); 
                log_info(logger, "Path recibido: %s", path);
                free(path);
                break;
			default:
				log_warning(logger, "Tipo de paquete no reconocido: %d.", paquete_storage->codigo_operacion);
				break;
            // Agrega más casos para otros tipos de mensajes
        }
        eliminar_paquete(paquete_storage);

	// master ---------

	conexion_master = crear_conexion(logger, ip_master, puerto_master); //conexion al master

    if (conexion_master == -1) {
		log_error(logger, "No se pudo conectar al master %s:%s", ip_master, puerto_master);
		return -1;
	}
	log_debug(logger, "Conexión al Master exitosa. IP Master: %s, Puerto Master: %s", ip_master, puerto_master);

    // Enviar el tipo de cliente
	enviar_tipo_cliente(logger, conexion_master, WORKER);
    

	t_paquete* paquete_master = recibir_paquete(logger, conexion_master);
	if (paquete_master == NULL) {
		log_error(logger, "No se pudo recibir el paquete inicial del Master. Desconectando.");
		liberar_conexion(logger, conexion_master);
		return -1;
	}

	if (paquete_master->codigo_operacion != PATH) {
		log_error(logger, "Tipo de paquete no válido. Se esperaba PATH. Desconectando.");
		eliminar_paquete(paquete_master);
		liberar_conexion(logger, conexion_master);
		return -1;
	}

	char* path = recv_path(logger, paquete_master); 
	log_debug(logger, "Path recibido: %s", path);
	free(path);
    eliminar_paquete(paquete_master);
	
	liberar_conexion(logger, conexion_storage);
	liberar_conexion(logger, conexion_master);
	// No se todavia cuando se termina el worker porque puede conectarse y desconectarse varias veces
	// terminar_programa(conexion_master, logger, config);

    return 0;
}
