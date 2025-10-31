#include "manejar_query_control.h"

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
    log_trace(logger, "[Query %d] Prioridad recibida: %d", pcb->id_query, pcb->prioridad);
    eliminar_paquete(paquete_prio);

    // TODO agregar cantidad de workers actuales al log
    log_info(logger, "## Se conecta un Query Control para ejecutar la Query"
         "%s con prioridad %d - Id asignado: %d. Nivel multiprogramación <CANTIDAD>",
         pcb->path_archivo_query, pcb->prioridad, pcb->id_query);

    
    // 4. Agregar a la cola de Ready y aguardar hasta que Worker ponga resultado
    agregar_a_cola_ready(pcb);

    // Bloqueo por condición: esperamos que pcb->result sea llenado por el Worker
    pthread_mutex_lock(pcb->mutex);
    while (pcb->result == NULL) {
        // Espera atomica: libera mutex y espera señal; al volver a despertar toma el mutex
        pthread_cond_wait(pcb->cond, pcb->mutex);
    }
    // Al salir del loop, pcb->result contiene el resultado
    pthread_mutex_unlock(pcb->mutex);

    /*
    // ... Código de recepción de PATH y PRIORIDAD ...
    // Asocia el FD del cliente al PCB para saber a dónde enviar el  resultado
    pcb->fd_cliente = fd_cliente; 
 

    // 6. BLOQUEO: Espera a que el Worker despierte este hilo con el resultado
    // (Esto requiere un mecanismo de sincronización que bloquee este hilo:
    //  - Podrías usar una Variable Condición específica para este PCB o FD,
    //  - o simplemente el hilo queda bloqueado en 'recibir_paquete' esperando la respuesta
    //    del Worker, aunque esto es menos robusto.)
    
    // Simplificado por ahora (requiere más lógica de sincronización):
    */
    
    // acá query control se despierta y manda la respuesta al fd correspondiente:
    log_debug(logger, "[MASTER] respuesta del worker: %s.", pcb->result);
    send_query_result(logger, fd_cliente, pcb->result);

    // ... El hilo despierta aquí ...
    // ... y al final, manejar la desconexión
    log_debug(logger, "[Query %d] Proceso finalizado. Cerrando conexión.", pcb->id_query);

    // Cleanup sync primitives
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
    pthread_mutex_lock(&MUTEX_COLA_READY);
    list_add(COLA_READY, pcb);
    pthread_mutex_unlock(&MUTEX_COLA_READY);

    sem_post(&SEM_TRABAJO_DISPONIBLE); 
}

char* aguardar_resultados(t_log* logger, int fd_cliente, t_pcb_query* pcb) {
    t_paquete* paquete = recibir_paquete(logger, fd_cliente);
    return recv_query_result(logger, paquete);
}
