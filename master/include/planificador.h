#include "master_globals.h"
#include "master_structures.h"
#ifndef PLANIFICADOR_H_
#define PLANIFICADOR_H_

t_pcb_query* planificador_fifo(t_list* cola_ready);
t_pcb_query* planificador_prioridad(t_list* cola_ready);

// Thread de aging automático
void* thread_aging(void* arg);

#endif // PLANIFICADOR_H_