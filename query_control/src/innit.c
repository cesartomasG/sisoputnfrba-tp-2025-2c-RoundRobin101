#include "innit.h"

t_log* iniciar_logger(char* level_str) {
	bool log_level_is_default = false;
	t_log_level level = log_level_from_string(level_str);

	if (level == -1) {
    	level = LOG_LEVEL_INFO;
		log_level_is_default = true;
	}

    t_log* logger = log_create("query_control.log", "QUERY_CONTROL", 1, level);

    // Solo logueamos la advertencia si el nivel fue forzado a default
    if (log_level_is_default) {
        log_warning(logger, "Nivel de log en la configuracion no es valido ('%s'). Usando 'INFO' por defecto.", level_str);
    }
    
    return logger;
}


t_config* iniciar_config(char* archivo_config)
{
	t_config* nuevo_config;
	nuevo_config = config_create(archivo_config);

	if (nuevo_config == NULL) {
    	printf("No se pudo leer el archivo query_control.config");
    	abort();
	}

	return nuevo_config;
} 

void leer_consola(t_log* logger)
{
	char* leido;

	// La primera te la dejo de yapa
	leido = readline("> ");

	// El resto, las vamos leyendo y logueando hasta recibir un string vacío
	while(strcmp(leido,"")!=0){
		// Loggeamos lo que leemos
		log_info(logger, leido);

		// Leemos la siguiente línea
		free(leido); // Liberamos la memoria de la línea anterior
		leido = readline("> ");
	}

	// ¡No te olvides de liberar las lineas antes de regresar!
	free(leido);
}

void terminar_programa(int conexion, t_log* logger, t_config* config)
{
	/* Y por ultimo, hay que liberar lo que utilizamos (conexion, log y config) 
	  con las funciones de las commons y del TP mencionadas en el enunciado */
	log_destroy(logger);
	config_destroy(config);
	liberar_conexion(logger, conexion);
}