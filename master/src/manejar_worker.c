#include "manejar_worker.h"

void manejar_worker(t_log* logger, int fd_cliente) {
    log_debug(logger, "Se conectó un Worker.");

    // 1. Espera pasivamente por trabajo (Consumidor)
    // Bloquea hasta que SEM_TRABAJO_DISPONIBLE > 0
    sem_wait(&SEM_TRABAJO_DISPONIBLE); 
    
    // 2. Ejecuta el Algoritmo de Selección (Planificación)
    pthread_mutex_lock(&MUTEX_COLA_READY);
        
    // **Llamamos a la función selectora global**
    t_pcb_query* pcb_a_ejecutar = g_selector_pcb(COLA_READY);
        
    pthread_mutex_unlock(&MUTEX_COLA_READY);

    // **Pasamos el proceso a EXEC**
    pthread_mutex_lock(&MUTEX_COLA_EXEC);    
    list_add(COLA_EXEC, pcb_a_ejecutar);
    pthread_mutex_unlock(&MUTEX_COLA_EXEC);

    // Aquí la lógica para recibir el ID del worker y enviarle paths
    if (pcb_a_ejecutar != NULL) {
        send_path(logger, fd_cliente, pcb_a_ejecutar->path_archivo_query);

        t_paquete* paquete = recibir_paquete(logger, fd_cliente);
        char* result = recv_query_result(logger, paquete);
        // Guardamos el resultado dentro del PCB y notificamos al Query_Control
        pthread_mutex_lock(pcb_a_ejecutar->mutex);
        pcb_a_ejecutar->result = result;
        // Señalamos la condición para despertar al hilo que espera por este PCB
        pthread_cond_signal(pcb_a_ejecutar->cond);
        pthread_mutex_unlock(pcb_a_ejecutar->mutex);

        // Eliminamos el PCB de la cola EXEC (si está) antes de pasar a EXIT
        pthread_mutex_lock(&MUTEX_COLA_EXEC);
        // buscar el pcb en la lista y removerlo
        int index = -1;
        for (int i = 0; i < list_size(COLA_EXEC); i++) {
            if (list_get(COLA_EXEC, i) == pcb_a_ejecutar) { index = i; break; }
        }
        if (index != -1) {
            list_remove(COLA_EXEC, index);
        }
        pthread_mutex_unlock(&MUTEX_COLA_EXEC);

        // **Pasamos el proceso a EXIT**
        pthread_mutex_lock(&MUTEX_COLA_EXIT);    
        list_add(COLA_EXIT, pcb_a_ejecutar);
        pthread_mutex_unlock(&MUTEX_COLA_EXIT);

    }

    /*
    if (pcb_a_ejecutar != NULL) {
        // 3. Ejecuta la Query
        log_info(logger, "Worker despacha Query %d", pcb_a_ejecutar->id_query);
        // ejecutar_query_logica(pcb_a_ejecutar); 
        
        // 4. Notifica al hilo Query_Control que la tarea terminó
        // (Despertar el hilo bloqueado en 'manejar_query_control' usando el fd_cliente/PCB)
        // despertar_hilo_cliente(pcb_a_ejecutar); 
    }
    */
}

