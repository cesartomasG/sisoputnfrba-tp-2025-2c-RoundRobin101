#include "manejar_worker.h"

void manejar_worker(t_log* logger, int fd_cliente) {
    log_debug(logger, "Se conectó un Worker.");

    // Aquí la lógica para recibir el ID del worker y enviarle paths
    char* path = "pathEjemplo.txt";
    send_path(logger, fd_cliente, path);

    /*
    // 1. Espera pasivamente por trabajo (Consumidor)
    // Bloquea hasta que SEM_TRABAJO_DISPONIBLE > 0
    sem_wait(&SEM_TRABAJO_DISPONIBLE); 

    // 2. Ejecuta el Algoritmo de Selección (Planificación)
    pthread_mutex_lock(&MUTEX_COLA_READY);
        
    // **Llamamos a la función selectora global**
    t_pcb_query* pcb_a_ejecutar = g_selector_pcb(COLA_READY);
        
    pthread_mutex_unlock(&MUTEX_COLA_READY);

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