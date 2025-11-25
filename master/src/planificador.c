#include "planificador.h"
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <commons/log.h>
#include <sys/socket.h>
#include <errno.h>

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

// Función auxiliar para verificar si el socket sigue conectado
static bool socket_esta_conectado(int fd_socket) {
    char buffer;
    int result = recv(fd_socket, &buffer, 1, MSG_PEEK | MSG_DONTWAIT);
    
    if (result == 0) {
        // Socket cerrado limpiamente
        return false;
    } else if (result < 0) {
        // Verificar el tipo de error
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            // No hay datos, pero el socket está conectado
            return true;
        } else {
            // Otro error (ECONNRESET, EPIPE, etc.) = desconectado
            return false;
        }
    }
    // Hay datos disponibles, el socket está conectado
    return true;
}

// Thread consolidado de monitoreo
void* thread_monitor_master(void* arg) {
    t_monitor_params* params = (t_monitor_params*)arg;
    t_log* logger = params->logger;
    int intervalo_aging_ms = params->tiempo_aging_ms;
    bool aging_habilitado = params->aging_habilitado;
    
    log_debug(logger, "Thread monitor master iniciado. Aging: %s, Intervalo: %d ms", 
              aging_habilitado ? "habilitado" : "deshabilitado", intervalo_aging_ms);
    
    time_t ultimo_aging = time(NULL);
    
    while (1) {
        sleep(1); // Verificar cada segundo
        
        // 1. Verificar desconexiones de Workers
        pthread_mutex_lock(&MUTEX_WORKERS);
        for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
            t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
            
            if (!socket_esta_conectado(wi->fd_worker)) {
                log_warning(logger, "Detectada desconexión del Worker %d (fd=%d)", 
                            wi->worker_id, wi->fd_worker);
                
                // Si estaba ejecutando una query, manejarla
                if (wi->ocupado && wi->pcb_actual != NULL) {
                    t_pcb_query* pcb = wi->pcb_actual;
                    
                    log_error(logger, "Worker %d se desconectó mientras ejecutaba Query %d", 
                              wi->worker_id, pcb->id_query);
                    
                    // Finalizar query con error
                    pthread_mutex_lock(pcb->mutex);
                    if (pcb->result == NULL) {
                        pcb->result = strdup("ERROR: Worker desconectado durante ejecución");
                    }
                    pthread_cond_signal(pcb->cond);
                    pthread_mutex_unlock(pcb->mutex);
                    
                    // Mover de EXEC a EXIT
                    pthread_mutex_lock(&MUTEX_COLA_EXEC);
                    int idx = -1;
                    for (int j = 0; j < list_size(COLA_EXEC); j++) {
                        if (list_get(COLA_EXEC, j) == pcb) { idx = j; break; }
                    }
                    if (idx != -1) {
                        list_remove(COLA_EXEC, idx);
                    }
                    pthread_mutex_unlock(&MUTEX_COLA_EXEC);
                    
                    pthread_mutex_lock(&MUTEX_COLA_EXIT);
                    list_add(COLA_EXIT, pcb);
                    pthread_mutex_unlock(&MUTEX_COLA_EXIT);
                }
                
                // Cancelar el thread del worker para evitar zombies
                pthread_cancel(wi->thread_id);
                
                // Remover worker de la lista
                list_remove(WORKERS_CONECTADOS, i);
                int cantidad_workers = list_size(WORKERS_CONECTADOS);
                
                log_info(logger, "## Se desconecta el Worker %d - Cantidad total de Workers: %d", 
                         wi->worker_id, cantidad_workers);
                
                close(wi->fd_worker);
                free(wi);
                i--; // Ajustar índice después de la remoción
            }
        }
        pthread_mutex_unlock(&MUTEX_WORKERS);
        
        // 2. Verificar desconexiones de Query_Control
        pthread_mutex_lock(&MUTEX_MAP_QC);
        t_list* keys = dictionary_keys(MAP_FD_QC_TO_PCB);
        
        for (int i = 0; i < list_size(keys); i++) {
            char* key = list_get(keys, i);
            int fd = atoi(key);
            t_pcb_query* pcb = dictionary_get(MAP_FD_QC_TO_PCB, key);
            
            if (pcb != NULL && !socket_esta_conectado(fd)) {
                log_warning(logger, "Detectada desconexión de Query_Control (fd=%d, Query %d)", 
                            fd, pcb->id_query);
                
                // Remover del diccionario
                dictionary_remove(MAP_FD_QC_TO_PCB, key);
                pthread_mutex_unlock(&MUTEX_MAP_QC);
                
                // Cancelar la query
                extern void cancelar_query(t_log* logger, t_pcb_query* pcb);
                cancelar_query(logger, pcb);
                
                // Reiniciar iteración
                list_destroy(keys);
                pthread_mutex_lock(&MUTEX_MAP_QC);
                keys = dictionary_keys(MAP_FD_QC_TO_PCB);
                i = -1;
            }
        }
        
        list_destroy(keys);
        pthread_mutex_unlock(&MUTEX_MAP_QC);
        
        // 3. Aplicar aging (si está habilitado)
        if (aging_habilitado) {
            time_t ahora = time(NULL);
            double segundos_desde_ultimo = difftime(ahora, ultimo_aging);
            
            if (segundos_desde_ultimo >= (intervalo_aging_ms / 1000.0)) {
                pthread_mutex_lock(&MUTEX_COLA_READY);
                
                for (int i = 0; i < list_size(COLA_READY); i++) {
                    t_pcb_query* pcb = list_get(COLA_READY, i);
                    
                    // Calcular tiempo transcurrido en READY
                    double segundos_en_ready = difftime(ahora, pcb->tiempo_ingreso_ready);
                    
                    // Si pasó al menos el intervalo completo y la prioridad puede mejorar
                    if (segundos_en_ready >= (intervalo_aging_ms / 1000.0) && pcb->prioridad > 0) {
                        int prioridad_anterior = pcb->prioridad;
                        pcb->prioridad--;
                        pcb->tiempo_ingreso_ready = ahora; // Reset del contador
                        
                        log_info(logger, "## %d Cambio de prioridad: %d - %d", 
                                 pcb->id_query, prioridad_anterior, pcb->prioridad);
                    }
                }
                
                pthread_mutex_unlock(&MUTEX_COLA_READY);
                ultimo_aging = ahora;
            }
        }
    }
    
    free(params);
    return NULL;
}