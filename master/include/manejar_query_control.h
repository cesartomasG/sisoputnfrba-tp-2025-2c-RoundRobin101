#ifndef MANEJAR_QUERY_CONTROL_H_
#define MANEJAR_QUERY_CONTROL_H_

#include <commons/log.h>
#include <utils/conexiones.h>
#include "master_globals.h"
#include "master_structures.h"

// Función que se encargará de toda la lógica del cliente query_control
void manejar_query_control(t_log* logger, int fd_cliente);
int obtener_proximo_id_query();
void agregar_a_cola_ready(t_pcb_query* pcb);

// Función para manejo de cancelación (usada por thread_monitor_master)
void cancelar_query(t_log* logger, t_pcb_query* pcb);

#endif