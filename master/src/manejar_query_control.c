#include "manejar_query_control.h"
#include "planificador.h"
#include "manejar_worker.h"
#include <string.h>

void manejar_query_control(t_log* logger, int fd_cliente) {
    
    log_debug(logger, "Se conectó un Query_Control. Asignando ID y procesando PCB.");

    // 1. Creación e inicialización del PCB

    int id_query = obtener_proximo_id_query();
    log_trace(logger, "ID asignado al Query_Control: %d", id_query);

    // Creamos sincronización por PCB
    pthread_mutex_t* mutex_proceso = malloc(sizeof(pthread_mutex_t));
    pthread_mutex_init(mutex_proceso, NULL);

    pthread_cond_t* cond_proceso = malloc(sizeof(pthread_cond_t));
    pthread_cond_init(cond_proceso, NULL);

    // Creamos el PCB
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

    // Inicializar campos de aging por PCB
    pcb->aging_thread = 0;
    pcb->aging_active = 0;
    pcb->aging_cancel = 0;
    pthread_mutex_init(&pcb->aging_mtx, NULL);
    pthread_cond_init(&pcb->aging_cv, NULL);

    // 2. Recibir PATH desde el Query Control

    t_paquete* paquete_path = recibir_paquete(logger, fd_cliente);

    // Validamos si el paquete es nulo o no coincide el código de operación
    if (paquete_path == NULL || paquete_path->codigo_operacion != PATH) {
        log_error(logger, "Error: Se esperaba PATH");
        // Liberamos recursos
        pthread_cond_destroy(cond_proceso);
        free(cond_proceso);
        pthread_mutex_destroy(mutex_proceso);
        free(mutex_proceso);
        free(pcb);
        liberar_conexion(logger, fd_cliente);
        eliminar_paquete(paquete_path);
        return;
    }

    pcb->path_archivo_query = recv_path(logger, paquete_path); 
    log_trace(logger, "[Query %d] Path recibido: %s", pcb->id_query, pcb->path_archivo_query);
    eliminar_paquete(paquete_path);

    // 3. Recibir PRIORIDAD de la query desde el Query Control

    t_paquete* paquete_prio = recibir_paquete(logger, fd_cliente);

    // Validamos si el paquete es nulo o no coincide el código de operación
    if (paquete_prio == NULL || paquete_prio->codigo_operacion != PRIORIDAD) {
        log_error(logger, "Error: Se esperaba PRIORIDAD o el cliente se desconectó.");
        // Liberamos recursos
        if (pcb->path_archivo_query) {
            free(pcb->path_archivo_query);
        }
        pthread_cond_destroy(cond_proceso);
        free(cond_proceso);
        pthread_mutex_destroy(mutex_proceso);
        free(mutex_proceso);
        free(pcb);
        liberar_conexion(logger, fd_cliente);
        return;
    }

    pcb->prioridad = recv_valor_numerico(logger, paquete_prio); // prioridad provista por Query_Control
    pcb->prioridad_original = pcb->prioridad;  // Guardar prioridad original de la query
    log_trace(logger, "[Query %d] Prioridad recibida: %d", pcb->id_query, pcb->prioridad);
    eliminar_paquete(paquete_prio);

    // 4. Obtenemos la cantidad de WORKERS conectados para informar nivel de multiprocesamiento del sistema

    pthread_mutex_lock(&MUTEX_WORKERS);
    int cantidad_workers = list_size(WORKERS_CONECTADOS);
    pthread_mutex_unlock(&MUTEX_WORKERS);
    
    log_info(logger, "## Se conecta un Query Control para ejecutar la Query %s con prioridad %d - ID asignado: %d. Nivel multiprocesamiento %d", pcb->path_archivo_query, pcb->prioridad, pcb->id_query, cantidad_workers);

    // 5. Registramos PCB para detectar desconexiones

    char fd_str[12];
    sprintf(fd_str, "%d", fd_cliente);

    pthread_mutex_lock(&MUTEX_MAP_QC);
    dictionary_put(MAP_FD_QC_TO_PCB, fd_str, pcb);
    pthread_mutex_unlock(&MUTEX_MAP_QC);
    
    // 6. Ingresamos el PCB a READY

    agregar_a_cola_ready(pcb);

    // Si el algoritmo de planificación lo permite, activamos el AGING por PCB
    if (AGING_HABILITADO) {
        iniciar_aging_por_pcb(pcb);
    }

    // 7. En caso de usar PRIORIDADES, evaluamos desalojo de query

    bool algoritmo_prioridad = (g_selector_pcb == &planificador_prioridad);

    if (algoritmo_prioridad) {
        bool hay_worker_libre = existe_worker_libre();

        if(!hay_worker_libre) {
            t_pcb_query* peor_exec = obtener_peor_pcb_en_exec();

            if (peor_exec && pcb->prioridad < peor_exec->prioridad) {
                int fd_worker_a_desalojar = obtener_fd_worker_de_pcb(peor_exec);

                if(fd_worker_a_desalojar != -1){
                    log_debug(logger, "Desalojo proactivo: Query %d (Prioridad = %d) desalojará a Query %d (Prioridad = %d)", pcb->id_query, pcb->prioridad, peor_exec->id_query, peor_exec->prioridad);
                
                    solicitar_desalojo_a_worker(logger, fd_worker_a_desalojar);
                }
            }
        }
    }

    // 7. Esperamos resultado del WORKER
    // Mientras no tenga respuesta, libera el mutex y espera señal. Al despertar, toma el mutex.
    pthread_mutex_lock(pcb->mutex);
    while (pcb->result == NULL) {
        pthread_cond_wait(pcb->cond, pcb->mutex);
    }
    pthread_mutex_unlock(pcb->mutex);

    // 8. Enviamos resultado al Query Control
    log_debug(logger, "[MASTER] respuesta del WORKER: %s.", pcb->result);
    send_query_result(logger, fd_cliente, pcb->result);

    // 9. Desregistramos y logueamos desconexión
    
    // Remover del diccionario de mapeo
    char fd_str_final[12];
    sprintf(fd_str_final, "%d", fd_cliente);
    pthread_mutex_lock(&MUTEX_MAP_QC);
    dictionary_remove(MAP_FD_QC_TO_PCB, fd_str_final);
    pthread_mutex_unlock(&MUTEX_MAP_QC);

    // Obtener cantidad de WORKERS para informarlo
    pthread_mutex_lock(&MUTEX_WORKERS);
    int cantidad_workers_final = list_size(WORKERS_CONECTADOS);
    pthread_mutex_unlock(&MUTEX_WORKERS);
    
    log_info(logger, "## Se desconecta un Query Control. Se finaliza la Query %d con prioridad %d. Nivel multiprocesamiento %d", pcb->id_query, pcb->prioridad, cantidad_workers_final);

    // 10. Removemos el PCB de la COLA_EXIT si fue agregado por el WORKER

    remover_pcb_de_exit(pcb);

    // 11. Limpieza final de recursos

    pthread_cond_destroy(cond_proceso);
    free(cond_proceso);
    pthread_mutex_destroy(mutex_proceso);
    free(mutex_proceso);
    if (pcb->result) free(pcb->result);
    free(pcb);

    liberar_conexion(logger, fd_cliente);
}

// ========== FUNCIONES AUXILIARES ==========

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

// Función para cancelar una query cuando el Query_Control se desconecta
void cancelar_query(t_log* logger, t_pcb_query* pcb) {
    
    log_debug(logger, "Query %d: Cancelando por desconexión de Query_Control", pcb->id_query);
    
    if (pcb->estado == READY) {
        // Si está en READY, movemos PCB directamente a EXIT
        remover_pcb_de_ready(pcb);
        
        // Mover a EXIT
        pthread_mutex_lock(&MUTEX_COLA_EXIT);
        list_add(COLA_EXIT, pcb);
        pthread_mutex_unlock(&MUTEX_COLA_EXIT);

        // Cancelar aging del PCB ahora que está en EXIT
        cancelar_aging_por_pcb(pcb);
        
        // Despertar el thread del Query_Control con resultado de cancelación
        pthread_mutex_lock(pcb->mutex);
        pcb->result = strdup("ERROR: Query_Control desconectado");
        pthread_cond_signal(pcb->cond);
        pthread_mutex_unlock(pcb->mutex);
        
    } else if (pcb->estado == EXEC) {
        // Si está en EXEC, solicitar desalojo al Worker
        log_debug(logger, "Query %d: Solicitando desalojo por cancelación", pcb->id_query);
        
        int fd_worker_a_desalojar = obtener_fd_worker_de_pcb(pcb);
        
        if (fd_worker_a_desalojar != -1) {
            // Solicitar desalojo
            solicitar_desalojo_a_worker(logger, fd_worker_a_desalojar);
            log_debug(logger, "Query %d: Desalojo solicitado al Worker (fd = %d)", pcb->id_query, fd_worker_a_desalojar);
            
            // El Worker devolverá el PCB con PC actualizado
            // y el manejar_worker lo moverá a READY
            // Luego este thread debe detectarlo y finalizarlo
            // Por ahora marcamos que debe ser cancelado cuando vuelva
            pcb->result = strdup("ERROR: Query_Control desconectado (cancelado desde EXEC)");
        }
    }
}

bool existe_worker_libre() {
    
    bool hay_libre = false;

    pthread_mutex_lock(&MUTEX_WORKERS);

    int cant = list_size(WORKERS_CONECTADOS);
    for (int i = 0; i < cant; i++) {
        t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
        if (!wi->ocupado) {
            hay_libre = true;
            break;
        }
    }

    pthread_mutex_unlock(&MUTEX_WORKERS);
    return hay_libre;
}

t_pcb_query* obtener_peor_pcb_en_exec() {
    pthread_mutex_lock(&MUTEX_COLA_EXEC);

    t_pcb_query* peor = NULL;
    int cant = list_size(COLA_EXEC);

    for (int i = 0; i < cant; i++) {
        t_pcb_query* pcb = list_get(COLA_EXEC, i);

        if (peor == NULL || pcb->prioridad > peor->prioridad) {
            peor = pcb;
        }
    }

    pthread_mutex_unlock(&MUTEX_COLA_EXEC);
    return peor;
}

int obtener_fd_worker_de_pcb(t_pcb_query* pcb) {
    
    int fd_worker = -1;

    pthread_mutex_lock(&MUTEX_WORKERS);

    int cant = list_size(WORKERS_CONECTADOS);
    for (int i = 0; i < cant; i++) {
        t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);

        // Debe estar ocupado y su PCB actual debe ser el buscado
        if (wi->ocupado && wi->pcb_actual == pcb) {
            fd_worker = wi->fd_worker;
            break;
        }
    }

    pthread_mutex_unlock(&MUTEX_WORKERS);

    return fd_worker;
}
