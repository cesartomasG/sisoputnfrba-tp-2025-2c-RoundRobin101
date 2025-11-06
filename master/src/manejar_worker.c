#include "manejar_worker.h"
#include <string.h>

static t_worker_info* buscar_worker_info(int fd_worker) {
    t_worker_info* found = NULL;
    pthread_mutex_lock(&MUTEX_WORKERS);
    for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
        t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
        if (wi->fd_worker == fd_worker) { found = wi; break; }
    }
    pthread_mutex_unlock(&MUTEX_WORKERS);
    return found;
}

void registrar_worker(int fd_worker) {
    t_worker_info* wi = malloc(sizeof(t_worker_info));
    wi->fd_worker = fd_worker;
    wi->ocupado = false;
    wi->pcb_actual = NULL;
    pthread_mutex_lock(&MUTEX_WORKERS);
    list_add(WORKERS_CONECTADOS, wi);
    pthread_mutex_unlock(&MUTEX_WORKERS);
}

void desregistrar_worker(int fd_worker) {
    pthread_mutex_lock(&MUTEX_WORKERS);
    int idx = -1;
    for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
        t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
        if (wi->fd_worker == fd_worker) { idx = i; break; }
    }
    if (idx != -1) {
        t_worker_info* wi = list_remove(WORKERS_CONECTADOS, idx);
        free(wi);
    }
    pthread_mutex_unlock(&MUTEX_WORKERS);
}

void solicitar_desalojo_a_worker(t_log* logger, int fd_worker) {
    // Enviar solo la orden de desalojo. El worker responderá con PCB (pc actualizado)
    send_valor_numerico(logger, fd_worker, DESALOJAR_QUERY, 0);
}

void manejar_worker(t_log* logger, int fd_cliente) {
    log_debug(logger, "Se conectó un Worker (fd=%d).", fd_cliente);
    registrar_worker(fd_cliente);

    while (1) {
        // 1. Espera pasivamente por trabajo (Consumidor)
        // Bloquea hasta que SEM_TRABAJO_DISPONIBLE > 0
        sem_wait(&SEM_TRABAJO_DISPONIBLE);

        // 2. Ejecuta el Algoritmo de Selección (Planificación)
        pthread_mutex_lock(&MUTEX_COLA_READY);
        // **Llamamos a la función selectora global**
        t_pcb_query* pcb_a_ejecutar = g_selector_pcb(COLA_READY);
        pthread_mutex_unlock(&MUTEX_COLA_READY);

        if (pcb_a_ejecutar == NULL) {
            // No había nada pese a semáforo, continuar
            continue;
        }

        // **Pasamos el proceso a EXEC**
        pthread_mutex_lock(&MUTEX_COLA_EXEC);
        list_add(COLA_EXEC, pcb_a_ejecutar);
        pthread_mutex_unlock(&MUTEX_COLA_EXEC);

        // Marcar worker como ocupado
        t_worker_info* wi = buscar_worker_info(fd_cliente);
        if (wi) {
            wi->ocupado = true;
            wi->pcb_actual = pcb_a_ejecutar;
        }

        // Aquí la lógica para enviarle el PCB al worker
        // Enviar PCB completo (query_id, path, program_counter)
        send_pcb(logger, fd_cliente, 
                 pcb_a_ejecutar->id_query, 
                 pcb_a_ejecutar->path_archivo_query, 
                 pcb_a_ejecutar->program_counter);

        // Esperar respuesta del Worker
        t_paquete* paquete = recibir_paquete(logger, fd_cliente);
        
        if (paquete == NULL) {
            log_error(logger, "Worker se desconectó inesperadamente durante ejecución de Query %d", 
                      pcb_a_ejecutar->id_query);
            
            // Manejar desconexión: finalizar query con error y notificar al Query_Control
            pthread_mutex_lock(pcb_a_ejecutar->mutex);
            pcb_a_ejecutar->result = strdup("ERROR: Worker desconectado durante ejecución");
            pthread_cond_signal(pcb_a_ejecutar->cond);  // Despertar al thread del Query_Control
            pthread_mutex_unlock(pcb_a_ejecutar->mutex);
            
            // Mover el PCB de EXEC a EXIT
            pthread_mutex_lock(&MUTEX_COLA_EXEC);
            int index = -1;
            for (int i = 0; i < list_size(COLA_EXEC); i++) {
                if (list_get(COLA_EXEC, i) == pcb_a_ejecutar) { index = i; break; }
            }
            if (index != -1) {
                list_remove(COLA_EXEC, index);
            }
            pthread_mutex_unlock(&MUTEX_COLA_EXEC);
            
            pthread_mutex_lock(&MUTEX_COLA_EXIT);
            list_add(COLA_EXIT, pcb_a_ejecutar);
            pthread_mutex_unlock(&MUTEX_COLA_EXIT);
            
            // Marcar worker como desregistrado y cerrar
            if (wi) {
                wi->ocupado = false;
                wi->pcb_actual = NULL;
            }
            desregistrar_worker(fd_cliente);
            log_info(logger, "## Query %d: Finalizada con error por desconexión de Worker", 
                     pcb_a_ejecutar->id_query);
            
            return; // terminar hilo del worker
        }

        // Verificar qué tipo de respuesta recibimos
        if (paquete->codigo_operacion == END) {
            // Query finalizó normalmente
            log_info(logger, "## Query %d: Finalizó correctamente", pcb_a_ejecutar->id_query);
            
            // TODO: Recibir el resultado final y notificar al Query_Control
            // Por ahora simulamos un resultado exitoso
            pthread_mutex_lock(pcb_a_ejecutar->mutex);
            pcb_a_ejecutar->result = strdup("Query finalizada exitosamente");
            pthread_cond_signal(pcb_a_ejecutar->cond);
            pthread_mutex_unlock(pcb_a_ejecutar->mutex);

            // Eliminamos el PCB de la cola EXEC
            pthread_mutex_lock(&MUTEX_COLA_EXEC);
            int index = -1;
            for (int i = 0; i < list_size(COLA_EXEC); i++) {
                if (list_get(COLA_EXEC, i) == pcb_a_ejecutar) { index = i; break; }
            }
            if (index != -1) {
                list_remove(COLA_EXEC, index);
            }
            pthread_mutex_unlock(&MUTEX_COLA_EXEC);

            // Pasamos el proceso a EXIT
            pthread_mutex_lock(&MUTEX_COLA_EXIT);    
            list_add(COLA_EXIT, pcb_a_ejecutar);
            pthread_mutex_unlock(&MUTEX_COLA_EXIT);

            // Marcar worker libre
            if (wi) {
                wi->ocupado = false;
                wi->pcb_actual = NULL;
            }
        } else if (paquete->codigo_operacion == PCB) {
            // Query fue desalojada, el Worker devuelve el PC actualizado
            uint32_t nuevo_pc = recv_valor_numerico(logger, paquete);
            log_info(logger, "## Query %d: Desalojada - PC actualizado: %u -> %u", 
                     pcb_a_ejecutar->id_query, pcb_a_ejecutar->program_counter, nuevo_pc);
            
            // Actualizar el PC en el PCB
            pcb_a_ejecutar->program_counter = nuevo_pc;

            // Mover de EXEC a READY para replanificar
            pthread_mutex_lock(&MUTEX_COLA_EXEC);
            int index = -1;
            for (int i = 0; i < list_size(COLA_EXEC); i++) {
                if (list_get(COLA_EXEC, i) == pcb_a_ejecutar) { index = i; break; }
            }
            if (index != -1) {
                list_remove(COLA_EXEC, index);
            }
            pthread_mutex_unlock(&MUTEX_COLA_EXEC);

            // Volver a READY
            pcb_a_ejecutar->estado = READY;
            pcb_a_ejecutar->tiempo_ingreso_ready = time(NULL);  // Reset timestamp para aging
            pthread_mutex_lock(&MUTEX_COLA_READY);
            list_add(COLA_READY, pcb_a_ejecutar);
            pthread_mutex_unlock(&MUTEX_COLA_READY);

            // Señalizar que hay trabajo disponible para otro Worker
            sem_post(&SEM_TRABAJO_DISPONIBLE);
            // Este worker queda libre para otra asignación
            if (wi) {
                wi->ocupado = false;
                wi->pcb_actual = NULL;
            }
        } else {
            log_warning(logger, "Respuesta inesperada del Worker: op_code=%d", paquete->codigo_operacion);
        }

        eliminar_paquete(paquete);
    } // while
}

