#include "planificador.h"
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <commons/log.h>
#include <sys/socket.h>
#include <errno.h>

extern t_log* logger;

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

t_pcb_query* planificador_fifo(t_list* cola_ready) {

    // Si la cola está vacía, no hay nada para planificar
    if (list_is_empty(cola_ready)) {
        return NULL;
    }

    // Extrae el PCB que lleva más tiempo esperando (el primero en la lista)
    return (t_pcb_query*) list_remove(cola_ready, 0); 
}

t_pcb_query* planificador_prioridad(t_list* cola_ready) {
    
    // Si la cola está vacía, no hay nada para planificar
    if (list_is_empty(cola_ready)) {
        return NULL;
    }

    t_pcb_query* mejor_pcb = NULL;
    int indice_a_remover = -1;

    // Buscar el PCB con la mejor prioridad (el menor valor)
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


// Hilo de aging por PCB: incrementa o decrementa prioridad mientras aging_active == 1
static void* pcb_aging_thread(void* arg) {
    
    t_pcb_query* pcb = (t_pcb_query*)arg;
    
    while (1) {
        
        pthread_mutex_lock(&pcb->aging_mtx);
        // Esperamos a que el AGING se active o se cancele
        while (!pcb->aging_active && !pcb->aging_cancel) {
            pthread_cond_wait(&pcb->aging_cv, &pcb->aging_mtx);
        }
        
        if (pcb->aging_cancel) {
            pthread_mutex_unlock(&pcb->aging_mtx);
            break;
        }
        
        pthread_mutex_unlock(&pcb->aging_mtx);

        // Cuando está activo, aplicar aging: reducir prioridad (mejor) si es posible
        if (!AGING_HABILITADO) {
            // Si aging está deshabilitado por configuración, esperar un tiempo y continuar
            usleep(1000 * 100);
            continue;
        }

        // Esperar el intervalo antes de aplicar AGING
        int intervalo = TIEMPO_AGING_MS > 0 ? TIEMPO_AGING_MS : 100;
        usleep(1000 * intervalo);
        
        // Confirmamos que el PCB sigue en READY
        pthread_mutex_lock(&MUTEX_COLA_READY);
        bool sigue_en_ready = false;
        
        for (int i = 0; i < list_size(COLA_READY); i++) {
            if (list_get(COLA_READY, i) == pcb) {
                sigue_en_ready = true;
                break;
            }
        }
        pthread_mutex_unlock(&MUTEX_COLA_READY);

        // Si ya no está en READY, pausar aging
        if (!sigue_en_ready) {
            pthread_mutex_lock(&pcb->aging_mtx);
            pcb->aging_active = 0;
            pthread_mutex_unlock(&pcb->aging_mtx);
            continue;
        }

        // Aplicamos AGING y evaluamos desalojo
        if (pcb->prioridad > 0) {
            int prioridad_anterior = pcb->prioridad;
            pcb->prioridad--;
            pcb->tiempo_ingreso_ready = time(NULL);
            
            // LOG OBLIGATORIO - CAMBIO DE PRIORIDAD DE QUERY
            log_info(logger, "## Query %d - Cambio de prioridad por AGING: %d - %d", pcb->id_query, prioridad_anterior, pcb->prioridad);
        
            // Luego del cambio de prioridad, evaluamos desalojo
            extern bool evaluar_desalojo();
            evaluar_desalojo();

            // Verificar si ESTE PCB sigue en READY después del desalojo
            pthread_mutex_lock(&MUTEX_COLA_READY);
            bool todavia_en_ready = false;
            for (int i = 0; i < list_size(COLA_READY); i++) {
                if (list_get(COLA_READY, i) == pcb) {
                    todavia_en_ready = true;
                    break;
                }
            }
            pthread_mutex_unlock(&MUTEX_COLA_READY);

            if (!todavia_en_ready) {
                // Este PCB fue seleccionado para ejecutar, pausar aging
                log_debug(logger, "Query %d: Fue seleccionada para ejecutar. Pausando aging.", pcb->id_query);
                pthread_mutex_lock(&pcb->aging_mtx);
                pcb->aging_active = 0;
                pthread_mutex_unlock(&pcb->aging_mtx);
            }
        }
    }
    return NULL;
}

// Inicia el hilo de aging para un pcb (si no existe)
void iniciar_aging_por_pcb(t_pcb_query* pcb) {
    
    pthread_mutex_lock(&pcb->aging_mtx);
    
    if (!pcb->aging_active && !pcb->aging_cancel) {
        pcb->aging_active = 1;
        // Si el hilo todavía no fue creado, crearlo
        if (pcb->aging_thread == 0) {
            pthread_create(&pcb->aging_thread, NULL, pcb_aging_thread, pcb);
        }
        pthread_cond_signal(&pcb->aging_cv);
    }
    pthread_mutex_unlock(&pcb->aging_mtx);
}

// Pausa el AGING para el PCB cuando sale de READY
void pausar_aging_por_pcb(t_pcb_query* pcb) {
    pthread_mutex_lock(&pcb->aging_mtx);
    pcb->aging_active = 0;
    pthread_mutex_unlock(&pcb->aging_mtx);
}

// Cancelar y finalizar el hilo de AGING del PCB (cuando se destruye)
void cancelar_aging_por_pcb(t_pcb_query* pcb) {
    pthread_mutex_lock(&pcb->aging_mtx);
    pcb->aging_cancel = 1;
    pthread_cond_signal(&pcb->aging_cv);
    pthread_mutex_unlock(&pcb->aging_mtx);
    
    // Si el hilo fue creado y es distinto del thread actual, esperar su finalización
    if (pcb->aging_thread != 0) {
        // Evitar hacer pthread_join sobre el mismo hilo
        if (!pthread_equal(pcb->aging_thread, pthread_self())) {
            pthread_join(pcb->aging_thread, NULL);
        }
        pcb->aging_thread = 0;
    }
}

// Thread consolidado de monitoreo
void* thread_monitor_master(void* arg) {
    
    t_monitor_params* params = (t_monitor_params*)arg;
    t_log* logger = params->logger;
    int intervalo_aging_ms = params->tiempo_aging_ms;
    bool aging_habilitado = params->aging_habilitado;
    
    log_debug(logger, "Thread monitor master iniciado. Aging: %s, Intervalo: %d ms", aging_habilitado ? "habilitado" : "deshabilitado", intervalo_aging_ms);
    
    time_t ultimo_aging = time(NULL);
    
    while (1) {
        sleep(1); // Verificar cada segundo
        
        // 1. Verificar desconexiones de Workers
        pthread_mutex_lock(&MUTEX_WORKERS);
        
        for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
            
            t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
            
            if (!socket_esta_conectado(wi->fd_worker)) {
                
                log_warning(logger, "Desconexión detectada del Worker %d", wi->worker_id);
                
                // Si estaba ejecutando una query, manejarla
                if (wi->ocupado && wi->pcb_actual != NULL) {
                    
                    t_pcb_query* pcb = wi->pcb_actual;
                    
                    log_error(logger, "Worker %d se desconectó mientras ejecutaba Query %d", wi->worker_id, pcb->id_query);
                    
                    // Finalizar query con error
                    pthread_mutex_lock(pcb->mutex);
                    
                    if (pcb->result == NULL) {
                        pcb->result = strdup("ERROR: Worker desconectado durante ejecución");
                    }
                    pthread_cond_signal(pcb->cond);
                    pthread_mutex_unlock(pcb->mutex);

                    // Sacamos el PCB de ejecución (EXEC)
                    remover_pcb_de_exec(pcb);

                    // Agregamos el PCB a EXIT
                    agregar_pcb_a_exit(pcb);
                }
                
                // Cancelar el thread del WORKER para evitar zombies
                pthread_cancel(wi->thread_id);
                
                // Remover WORKER de la lista
                list_remove(WORKERS_CONECTADOS, i);
                
                // Informamos desconexión y cantidad de WORKERS activos
                int cantidad_workers = list_size(WORKERS_CONECTADOS);
                
                log_info(logger, "## Se desconecta el Worker %d - Cantidad total de Workers: %d", wi->worker_id, cantidad_workers);
                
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
                
                log_warning(logger, "Detectada desconexión de Query_Control (fd=%d, Query %d)", fd, pcb->id_query);
                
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
    }
    
    free(params);
    return NULL;
}

bool evaluar_desalojo() {
    
    // 1. Obtener la query con mayor prioridad en READY (número más chico)
    t_pcb_query* mejor_pcb_en_ready = obtener_mejor_pcb_en_ready();

    if (mejor_pcb_en_ready == NULL) {
        return false;
    }

    // 2. Obtener la query con menor prioridad en EXEC (número más grande)
    t_pcb_query* peor_pcb_en_exec = obtener_peor_pcb_en_exec();

    if (peor_pcb_en_exec == NULL) {
        return false;
    }

    // 3. Comparamos y solo desalojamos si mejor_pcb_en_ready tiene más prioridad que peor_pcb_en_exec
    if (mejor_pcb_en_ready->prioridad < peor_pcb_en_exec->prioridad) {
        // Buscar el worker que ejecuta peor_exec
        int fd_worker_a_desalojar = -1;
        int worker_id = -1;
        
        pthread_mutex_lock(&MUTEX_WORKERS);
        for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
            t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
            if (wi->ocupado && wi->pcb_actual == peor_pcb_en_exec) {
                fd_worker_a_desalojar = wi->fd_worker;
                worker_id = wi->worker_id;
                break;
            }
        }
        pthread_mutex_unlock(&MUTEX_WORKERS);

        if (fd_worker_a_desalojar != -1) {
            log_debug(logger, "Desalojo: Query %d (Prioridad: %d en READY) desalojará a Query %d (Prioridad: %d en EXEC)",
                      mejor_pcb_en_ready->id_query, mejor_pcb_en_ready->prioridad, 
                      peor_pcb_en_exec->id_query, peor_pcb_en_exec->prioridad);
            
            extern void solicitar_desalojo_a_worker(t_log* logger, int fd_worker);
            solicitar_desalojo_a_worker(logger, fd_worker_a_desalojar);
            return true;
        }
    }

    return false;

}

bool puede_desalojar_pcb(t_pcb_query* pcb) {
    
    if (!pcb) return false;
    
    t_pcb_query* peor_pcb_en_exec = obtener_peor_pcb_en_exec();
    
    // Si no hay queries en EXEC, no puede desalojar
    if (peor_pcb_en_exec == NULL) {
        return false;
    }
    
    // Puede desalojar si su prioridad es mejor (número menor)
    return pcb->prioridad < peor_pcb_en_exec->prioridad;
}



// Funciones auxiliares para mover PCBS entre estados
void agregar_pcb_a_exec(t_pcb_query* pcb) { 
    pthread_mutex_lock(&MUTEX_COLA_EXEC);
    list_add(COLA_EXEC, pcb);
    pthread_mutex_unlock(&MUTEX_COLA_EXEC);
}

void remover_pcb_de_exec(t_pcb_query* pcb) {

    pthread_mutex_lock(&MUTEX_COLA_EXEC);
    
    int idx = -1;
    int cant = list_size(COLA_EXEC);

    for (int i = 0; i < cant; i++) {
        if (list_get(COLA_EXEC, i) == pcb) {
            idx = i;
            break;
        }
    }

    if (idx != -1) {
        list_remove(COLA_EXEC, idx);
    }

    pthread_mutex_unlock(&MUTEX_COLA_EXEC);
}

void agregar_pcb_a_exit(t_pcb_query* pcb) {
    pthread_mutex_lock(&MUTEX_COLA_EXIT);
    list_add(COLA_EXIT, pcb);
    pthread_mutex_unlock(&MUTEX_COLA_EXIT);
}

void remover_pcb_de_exit(t_pcb_query* pcb) {
    
    pthread_mutex_lock(&MUTEX_COLA_EXIT);

    int idx = -1;
    int cant = list_size(COLA_EXIT);

    for (int i = 0; i < cant; i++) {
        if (list_get(COLA_EXIT, i) == pcb) {
            idx = i;
            break;
        }
    }

    if (idx != -1) {
        list_remove(COLA_EXIT, idx);
    }

    pthread_mutex_unlock(&MUTEX_COLA_EXIT);
}

void agregar_pcb_a_ready(t_pcb_query* pcb) {
    // Marcar timestamp de ingreso a READY para aging
    pcb->tiempo_ingreso_ready = time(NULL);
    
    pthread_mutex_lock(&MUTEX_COLA_READY);
    list_add(COLA_READY, pcb);
    pthread_mutex_unlock(&MUTEX_COLA_READY);

    sem_post(&SEM_TRABAJO_DISPONIBLE); 
}

void remover_pcb_de_ready(t_pcb_query* pcb) {

    pthread_mutex_lock(&MUTEX_COLA_READY);

    int idx = -1;
    int cant = list_size(COLA_READY);

    for (int i = 0; i < cant; i++) {
        if (list_get(COLA_READY, i) == pcb) {
            idx = i;
            break;
        }
    }

    if (idx != -1) {
        list_remove(COLA_READY, idx);
        //log_debug(logger, "Query %d: Removida de READY por cancelación", pcb->id_query);
    }

    pthread_mutex_unlock(&MUTEX_COLA_READY);
}

t_pcb_query* obtener_peor_pcb_en_exec() {
    
    pthread_mutex_lock(&MUTEX_COLA_EXEC);
    t_pcb_query* peor = NULL;
    
    for (int i = 0; i < list_size(COLA_EXEC); i++) {
        t_pcb_query* pcb = list_get(COLA_EXEC, i);
        if (peor == NULL || pcb->prioridad > peor->prioridad) {
            peor = pcb;
        }
    }
    pthread_mutex_unlock(&MUTEX_COLA_EXEC);
    return peor;
}

t_pcb_query* obtener_mejor_pcb_en_ready() {
    
    pthread_mutex_lock(&MUTEX_COLA_READY);
    t_pcb_query* mejor = NULL;

    for (int i = 0; i < list_size(COLA_READY); i++) {
        t_pcb_query* pcb = list_get(COLA_READY, i);
        if (mejor == NULL || pcb->prioridad < mejor->prioridad) {
            mejor = pcb;
        }
    }
    pthread_mutex_unlock(&MUTEX_COLA_READY);
    return mejor;
}