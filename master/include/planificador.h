#ifndef PLANIFICADOR_H_
#define PLANIFICADOR_H_

#include <stdbool.h>
#include <commons/log.h>
#include "master_globals.h"
#include "master_structures.h"

// Estructura para parámetros del thread de monitoreo
typedef struct {
    t_log* logger;
    int tiempo_aging_ms;
    bool aging_habilitado;
} t_monitor_params;

t_pcb_query* planificador_fifo(t_list* cola_ready);
t_pcb_query* planificador_prioridad(t_list* cola_ready);

// Thread consolidado de monitoreo (aging + desconexiones)
void* thread_monitor_master(void* arg);

// Helpers para aging por-pcb
void iniciar_aging_por_pcb(t_pcb_query* pcb);
void pausar_aging_por_pcb(t_pcb_query* pcb);
void cancelar_aging_por_pcb(t_pcb_query* pcb);
void verificar_desalojo_por_prioridad(t_pcb_query* pcb_ready);

// Funciones para mover PCBs de estados
void remover_pcb_de_exec(t_pcb_query* pcb);
void remover_pcb_de_exit(t_pcb_query* pcb);
void agregar_pcb_a_exit(t_pcb_query* pcb);
void remover_pcb_de_ready(t_pcb_query* pcb);

#endif // PLANIFICADOR_H_