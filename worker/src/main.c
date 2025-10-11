#include "innit.h"
#include "query_interpreter.h"
#include <pthread.h>
#include <semaphore.h>
#include <commons/collections/queue.h>

t_queue* cola_paquetes_master;
t_queue* cola_paquetes_storage;
sem_t sem_master;
sem_t sem_storage;

typedef struct {
    int conexion;
    t_log* logger;
} hilo_args_t;

// Creamos hilos que escuchan y encolan lo que reciben de los módulos Master y Storage

void* hilo_master(void* args) {
    hilo_args_t* hargs = (hilo_args_t*) args;

    while (1) {
        t_paquete* paquete = recibir_paquete(hargs->logger, hargs->conexion);

        if (!paquete){
			log_error(hargs->logger, "Conexión con Master perdida. Finalizando hilo.");
            // Liberar recursos si corresponde
            close(hargs->conexion);
			break;
		}
		
        queue_push(cola_paquetes_master, paquete);
        sem_post(&sem_master);
    }
    return NULL;
}

void* hilo_storage(void* args) {
    hilo_args_t* hargs = (hilo_args_t*) args;

    while (1) {
        t_paquete* paquete = recibir_paquete(hargs->logger, hargs->conexion);

        if (!paquete){
			log_error(hargs->logger, "Conexión con Storage perdida. Finalizando hilo.");
            // Liberar recursos si corresponde
            close(hargs->conexion);
			break;
		}

        queue_push(cola_paquetes_storage, paquete);
        sem_post(&sem_storage);
    }
    return NULL;
}

// Creamos hilos que procesan los paquetes en cola según el código de operación

void* hilo_worker_master(void* args) {
    t_log* logger = (t_log*) args;

    while (1) {
        sem_wait(&sem_master);
        t_paquete* paquete = queue_pop(cola_paquetes_master);

		if (paquete == NULL) {
        log_error(logger, "No se pudo recibir el paquete inicial del Master. Desconectando.");
        liberar_conexion(logger, conexion_master); // Me falta arreglar el pasar la conexión por parámetro o en todo caso no validarla ya que se validó anteriormente en el otro hilo
        return -1;
    	}

        switch (paquete->codigo_operacion) {
            case PATH: {
                char* path = recv_path(logger, paquete);
                log_info(logger, "Query recibida desde Master: %s", path);

                // Ejecutar la query
                realizar_query(logger, path, 1, 0); // query_id y conexion_storage por parametrizar

                free(path);
                break;
            }
            default:
                log_warning(logger, "Operación no reconocida desde Master: %d", paquete->codigo_operacion);
                break;
        }

        eliminar_paquete(paquete);
    }
    return NULL;
}

void* hilo_worker_storage(void* args) {
    t_log* logger = (t_log*) args;

    while (1) {
        sem_wait(&sem_storage);
        t_paquete* paquete = queue_pop(cola_paquetes_storage);

        if (paquete == NULL) {
        log_debug(logger, "Worker desconectado. Finalizando.");
        liberar_conexion(logger, conexion_storage); // Me falta arreglar el pasar la conexión por parámetro o en todo caso no validarla ya que se validó anteriormente en el otro hilo
        return -1;
    	}

        switch (paquete->codigo_operacion) {
            case PATH: {
                char* path = recv_path(logger, paquete);
                log_info(logger, "Path recibido desde Storage: %s", path);
                free(path);
                break;
            }
            default:
                log_warning(logger, "Operación no reconocida desde Storage: %d", paquete->codigo_operacion);
                break;
        }

        eliminar_paquete(paquete);
    }
    return NULL;
}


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

	// Inicializamos las colas y semaforos
    cola_paquetes_master = queue_create();
    cola_paquetes_storage = queue_create();
    sem_init(&sem_master, 0, 0);
    sem_init(&sem_storage, 0, 0);

	// Conexión con módulos Storage y Master
	
	// Conexión al módulo Storage

	conexion_storage = crear_conexion(logger, ip_storage, puerto_storage);

	// Si falla la conexión, lo informamos. Si se realiza la conexión, se informa en el log.
	if (conexion_storage == -1) {
		log_error(logger, "No se pudo conectar al storage %s:%s", ip_storage, puerto_storage);
		return -1;
	}
	log_debug(logger, "Conexión al Storage exitosa. IP Storage: %s, Puerto Storage: %s", ip_storage, puerto_storage);


	// Conexión al módulo Master

	conexion_master = crear_conexion(logger, ip_master, puerto_master);

	// Si falla la conexión, lo informamos. Si se realiza la conexión, se informa en el log.
    if (conexion_master == -1) {
		log_error(logger, "No se pudo conectar al master %s:%s", ip_master, puerto_master);
		return -1;
	}
	log_debug(logger, "Conexión al Master exitosa. IP Master: %s, Puerto Master: %s", ip_master, puerto_master);

	// Le informamos al Master que se ha conectado el Worker
	enviar_tipo_cliente(logger, conexion_master, WORKER);

	// Creamos los hilos
	hilo_args_t args_master = { .logger = logger, .conexion = conexion_master };
    hilo_args_t args_storage = { .logger = logger, .conexion = conexion_storage };

    pthread_t th_master, th_storage, th_worker_master, th_worker_storage;

    pthread_create(&th_master, NULL, hilo_master, &args_master);
    pthread_create(&th_storage, NULL, hilo_storage, &args_storage);
    pthread_create(&th_worker_master, NULL, hilo_worker_master, logger);
    pthread_create(&th_worker_storage, NULL, hilo_worker_storage, logger);

	// Utilizamos join para mantener el main abierto hasta que finalicen los hilos
	pthread_join(th_master, NULL);
    pthread_join(th_storage, NULL);
    pthread_join(th_worker_master, NULL);
    pthread_join(th_worker_storage, NULL);

	liberar_conexion(logger, conexion_storage);
	liberar_conexion(logger, conexion_master);
	// No se todavia cuando se termina el worker porque puede conectarse y desconectarse varias veces
	// terminar_programa(conexion_master, logger, config);

	return 0;

	/* FORMA SECUENCIAL. DEBEMOS MODIFICARLA POR HILOS*/ //Se debería eliminar pero lo dejo por las dudas
	/*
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
	*/

}
