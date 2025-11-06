#include "planificador.h"
#include <unistd.h>
#include <commons/log.h>

extern t_log* logger;

t_pcb_query* planificador_fifo(t_list* cola_ready) {
    // En una t_list, el primer elemento (índice 0) es el FIFO.
    // list_remove_element(cola_ready, pcb) no existe, usamos list_remove(index).

    if (list_is_empty(cola_ready)) {
        return NULL;
    }

    // Extrae el PCB que lleva más tiempo esperando (el primero en la lista)
    return (t_pcb_query*) list_remove(cola_ready, 0); 
}

t_pcb_query* planificador_prioridad(t_list* cola_ready) {
    if (list_is_empty(cola_ready)) return NULL;

    t_pcb_query* mejor_pcb = NULL;
    int indice_a_remover = -1;

    // Lógica de búsqueda: encontrar el PCB con la mejor prioridad (ej: el menor valor)
    for (int i = 0; i < list_size(cola_ready); i++) {
        t_pcb_query* pcb_actual = list_get(cola_ready, i);

        if (mejor_pcb == NULL || pcb_actual->prioridad < mejor_pcb->prioridad) {
            mejor_pcb = pcb_actual;
            indice_a_remover = i;
        }
    }

    // Remover de la lista y retornar
    if (indice_a_remover != -1) {
        return (t_pcb_query*) list_remove(cola_ready, indice_a_remover);
    }
    return NULL;
}

// Thread de aging automático
void* thread_aging(void* arg) {
    int intervalo_ms = *((int*)arg);
    
    log_info(logger, "Thread de aging iniciado. Intervalo: %d ms", intervalo_ms);
    
    while (1) {
        // Dormir el intervalo especificado (convertir ms a microsegundos)
        usleep(intervalo_ms * 1000);
        
        // Recorrer COLA_READY y aplicar aging
        pthread_mutex_lock(&MUTEX_COLA_READY);
        
        for (int i = 0; i < list_size(COLA_READY); i++) {
            t_pcb_query* pcb = list_get(COLA_READY, i);
            
            // Calcular tiempo transcurrido en READY
            time_t ahora = time(NULL);
            double segundos_en_ready = difftime(ahora, pcb->tiempo_ingreso_ready);
            
            // Si pasó al menos el intervalo completo y la prioridad puede mejorar
            if (segundos_en_ready >= (intervalo_ms / 1000.0) && pcb->prioridad > 0) {
                pcb->prioridad--;
                pcb->tiempo_ingreso_ready = ahora; // Reset del contador
                
                log_info(logger, "## Aging: Query %d - Prioridad actualizada: %d -> %d (Original: %d)", 
                         pcb->id_query, pcb->prioridad + 1, pcb->prioridad, pcb->prioridad_original);
            }
        }
        
        pthread_mutex_unlock(&MUTEX_COLA_READY);
    }
    
    return NULL;
}