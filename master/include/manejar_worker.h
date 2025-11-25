#ifndef MANEJAR_WORKER_H_
#define MANEJAR_WORKER_H_

#include <commons/log.h>
#include <utils/conexiones.h>
#include "master_globals.h"
#include "master_structures.h"

// Función que se encargará de toda la lógica del cliente worker
void manejar_worker(t_log* logger, int fd_cliente, pthread_t thread_id);

// Helpers para administración de workers
void registrar_worker(t_log* logger, int fd_worker, int worker_id, pthread_t thread_id);
void desregistrar_worker(int fd_worker);

// Solicitud de desalojo (a implementar en paso siguiente)
void solicitar_desalojo_a_worker(t_log* logger, int fd_worker);

#endif