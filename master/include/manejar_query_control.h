#ifndef MANEJAR_QUERY_CONTROL_H_
#define MANEJAR_QUERY_CONTROL_H_

#include <commons/log.h>
#include <utils/conexiones.h>
#include "master_globals.h"
#include "master_structures.h"

// Función principal: se encarga de la lógica del Query Control
void manejar_query_control(t_log* logger, int fd_cliente);

// Funciones auxiliares
int obtener_proximo_id_query();
void agregar_a_cola_ready(t_pcb_query* pcb);
void cancelar_query(t_log* logger, t_pcb_query* pcb);
bool existe_worker_libre();
t_pcb_query* obtener_peor_pcb_en_exec();
int obtener_fd_worker_de_pcb(t_pcb_query* pcb);

#endif