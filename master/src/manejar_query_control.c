#include "manejar_query_control.h"
#include "planificador.h"
#include "manejar_worker.h"

void manejar_query_control(t_log* logger, int fd_cliente) {
    log_debug(logger, "Se conectó un Query_Control. Asignando ID y procesando PCB.");

    // 1. Inicialización del PCB
    int id_query = obtener_proximo_id_query();
    log_trace(logger, "ID asignado al Query_Control: %d", id_query);

    pthread_mutex_t* mutex_proceso = malloc(sizeof(pthread_mutex_t));
    pthread_mutex_init(mutex_proceso, NULL);
    pthread_cond_t* cond_proceso = malloc(sizeof(pthread_cond_t));
    pthread_cond_init(cond_proceso, NULL);

    t_pcb_query* pcb = malloc(sizeof(t_pcb_query));
    pcb->id_query = id_query;
    pcb->estado = READY;
    pcb->path_archivo_query = NULL;
    pcb->mutex = mutex_proceso;
    pcb->cond = cond_proceso;
    pcb->result = NULL;
    pcb->fd_query_control = fd_cliente;  // Guardar el FD para notificaciones
    pcb->program_counter = 0;  // Inicializar PC en 0
    pcb->tiempo_ingreso_ready = 0;  // Se inicializa cuando entra a READY
    pcb->prioridad_original = 0;  // Se setea después de recibir prioridad

    // 2. Recibir PATH
    t_paquete* paquete_path = recibir_paquete(logger, fd_cliente);
    if (paquete_path == NULL || paquete_path->codigo_operacion != PATH) {
        log_error(logger, "Error: Se esperaba PATH");
        // Cleanup sync primitives
        pthread_cond_destroy(cond_proceso);
        free(cond_proceso);
        pthread_mutex_destroy(mutex_proceso);
        free(mutex_proceso);
        free(pcb);
        liberar_conexion(logger, fd_cliente);
        return;
    }
    pcb->path_archivo_query = recv_path(logger, paquete_path); 
    log_trace(logger, "[Query %d] Path recibido: %s", id_query, pcb->path_archivo_query);
    eliminar_paquete(paquete_path);

    // 3. Recibir PRIORIDAD
    t_paquete* paquete_prio = recibir_paquete(logger, fd_cliente);
    if (paquete_prio == NULL || paquete_prio->codigo_operacion != PRIORIDAD) {
        log_error(logger, "Error: Se esperaba PRIORIDAD o el cliente se desconectó.");
        // Implementar lógica de liberación/manejo de error (incluyendo pcb->path_archivo_query)
        // Liberar recursos correctamente
        if (pcb->path_archivo_query) free(pcb->path_archivo_query);
        pthread_cond_destroy(cond_proceso);
        free(cond_proceso);
        pthread_mutex_destroy(mutex_proceso);
        free(mutex_proceso);
        free(pcb);
        liberar_conexion(logger, fd_cliente);
        return;
    }
    pcb->prioridad = recv_valor_numerico(logger, paquete_prio); // Suponiendo una función 'recv_prioridad'
    pcb->prioridad_original = pcb->prioridad;  // Guardar prioridad original
    log_trace(logger, "[Query %d] Prioridad recibida: %d", pcb->id_query, pcb->prioridad);
    eliminar_paquete(paquete_prio);

    // TODO agregar cantidad de workers actuales al log
    log_info(logger, "## Se conecta un Query Control para ejecutar la Query"
         "%s con prioridad %d - Id asignado: %d. Nivel multiprogramación <CANTIDAD>",
         pcb->path_archivo_query, pcb->prioridad, pcb->id_query);

    
    // 4. Agregar a la cola de Ready
    agregar_a_cola_ready(pcb);

    // 4.1 Proactivo: Si el algoritmo es de prioridades/aging, evaluar desalojo
    // Nota: simple detection del algoritmo leyendo el selector actual (g_selector_pcb == planificador_prioridad)
    bool algoritmo_prioridad = (g_selector_pcb == &planificador_prioridad);
    if (algoritmo_prioridad) {
        // Ver si hay worker libre
        bool hay_libre = false;
        pthread_mutex_lock(&MUTEX_WORKERS);
        for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
            t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
            if (!wi->ocupado) { hay_libre = true; break; }
        }
        pthread_mutex_unlock(&MUTEX_WORKERS);

        if (!hay_libre) {
            // Buscar en EXEC la query con menor prioridad (peor)
            pthread_mutex_lock(&MUTEX_COLA_EXEC);
            t_pcb_query* peor_exec = NULL;
            for (int i = 0; i < list_size(COLA_EXEC); i++) {
                t_pcb_query* e = list_get(COLA_EXEC, i);
                if (peor_exec == NULL || e->prioridad > peor_exec->prioridad) {
                    peor_exec = e;
                }
            }
            pthread_mutex_unlock(&MUTEX_COLA_EXEC);

            if (peor_exec != NULL && pcb->prioridad < peor_exec->prioridad) {
                // Identificar el worker que ejecuta peor_exec
                int fd_worker_a_desalojar = -1;
                pthread_mutex_lock(&MUTEX_WORKERS);
                for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
                    t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
                    if (wi->ocupado && wi->pcb_actual == peor_exec) {
                        fd_worker_a_desalojar = wi->fd_worker; break;
                    }
                }
                pthread_mutex_unlock(&MUTEX_WORKERS);

                if (fd_worker_a_desalojar != -1) {
                    log_info(logger, "## Desalojo proactivo: Query %d (prio %d) desalojará a Query %d (prio %d)",
                             pcb->id_query, pcb->prioridad, peor_exec->id_query, peor_exec->prioridad);
                    solicitar_desalojo_a_worker(logger, fd_worker_a_desalojar);
                }
            }
        }
    }

    // Bloqueo por condición: esperamos que pcb->result sea llenado por el Worker
    pthread_mutex_lock(pcb->mutex);
    while (pcb->result == NULL) {
        // Espera atomica: libera mutex y espera señal; al volver a despertar toma el mutex
        pthread_cond_wait(pcb->cond, pcb->mutex);
    }
    // Al salir del loop, pcb->result contiene el resultado
    pthread_mutex_unlock(pcb->mutex);

    // acá query control se despierta y manda la respuesta al fd correspondiente:
    log_debug(logger, "[MASTER] respuesta del worker: %s.", pcb->result);
    send_query_result(logger, fd_cliente, pcb->result);

    log_debug(logger, "[Query %d] Proceso finalizado. Cerrando conexión.", pcb->id_query);

    // Remover PCB de COLA_EXIT si fue agregado por el Worker
    pthread_mutex_lock(&MUTEX_COLA_EXIT);
    int idx_exit = -1;
    for (int i = 0; i < list_size(COLA_EXIT); i++) {
        if (list_get(COLA_EXIT, i) == pcb) { idx_exit = i; break; }
    }
    if (idx_exit != -1) { list_remove(COLA_EXIT, idx_exit); }
    pthread_mutex_unlock(&MUTEX_COLA_EXIT);

    pthread_cond_destroy(cond_proceso);
    free(cond_proceso);
    pthread_mutex_destroy(mutex_proceso);
    free(mutex_proceso);
    
    // Free result string if allocated by worker/recv
    if (pcb->result) free(pcb->result);
    free(pcb);
    liberar_conexion(logger, fd_cliente);
}


int obtener_proximo_id_query() {
    int nuevo_id;
   
    pthread_mutex_lock(&mutex_query_id); 
    nuevo_id = query_id_counter++;
    pthread_mutex_unlock(&mutex_query_id);
    
    return nuevo_id;
}

void agregar_a_cola_ready(t_pcb_query* pcb) {
    // Marcar timestamp de ingreso a READY para aging
    pcb->tiempo_ingreso_ready = time(NULL);
    
    pthread_mutex_lock(&MUTEX_COLA_READY);
    list_add(COLA_READY, pcb);
    pthread_mutex_unlock(&MUTEX_COLA_READY);

    sem_post(&SEM_TRABAJO_DISPONIBLE); 
}

char* aguardar_resultados(t_log* logger, int fd_cliente, t_pcb_query* pcb) {
    t_paquete* paquete = recibir_paquete(logger, fd_cliente);
    return recv_query_result(logger, paquete);
}
