#include "planificador.h"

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