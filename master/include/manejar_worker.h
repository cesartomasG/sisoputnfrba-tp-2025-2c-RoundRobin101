#ifndef MANEJAR_WORKER_H_
#define MANEJAR_WORKER_H_

#include <commons/log.h>
#include <utils/conexiones.h>
#include "master_globals.h"
#include "master_structures.h"

// Función que se encargará de toda la lógica del cliente worker
void manejar_worker(t_log* logger, int fd_cliente);

#endif