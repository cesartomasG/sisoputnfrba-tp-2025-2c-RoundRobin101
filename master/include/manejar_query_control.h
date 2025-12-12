#ifndef MANEJAR_QUERY_CONTROL_H_
#define MANEJAR_QUERY_CONTROL_H_

#include <commons/log.h>
#include <utils/conexiones.h>
#include "master_globals.h"
#include "master_structures.h"

// ========== FUNCION PRINCIPAL ==========
void manejar_query_control(t_log* logger, int fd_cliente);

// ========== FUNCIONES AUXILIARES ==========
int obtener_proximo_id_query();
void cancelar_query(t_log* logger, t_pcb_query* pcb);
bool existe_worker_libre();
int obtener_fd_worker_de_pcb(t_pcb_query* pcb);

#endif