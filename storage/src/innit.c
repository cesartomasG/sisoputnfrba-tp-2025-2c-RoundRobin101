#include "innit.h"


t_config* iniciar_config(char* archivo_config)
{
	t_config* nuevo_config;
	nuevo_config = config_create(archivo_config);

	if (nuevo_config == NULL) {
	    fprintf(stderr, "No se pudo leer el archivo storage.config: %s\n", archivo_config);
	    return NULL;
	}

	return nuevo_config;
} 

t_log* iniciar_logger(char* level_str) {
	bool log_level_is_default = false;
	t_log_level level = log_level_from_string(level_str);

	if (level == -1) {
    	level = LOG_LEVEL_INFO;
		log_level_is_default = true;
	}

    t_log* logger = log_create("storage.log", "STORAGE", 1, level);

    if (log_level_is_default) {
        log_warning(logger, "Nivel de log en la configuracion no es valido ('%s'). Usando 'INFO' por defecto.", level_str);
    }
    
    return logger;
}

void terminar_programa(int conexion, t_log* logger, t_config* config)
{
	liberar_conexion(logger, conexion);
	log_destroy(logger);
	config_destroy(config);
}