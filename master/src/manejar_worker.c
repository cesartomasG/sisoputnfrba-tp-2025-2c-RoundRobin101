#include "manejar_worker.h"
#include <utils/protocolo.h>
#include <string.h>
#include "planificador.h"

// ========== FUNCIÓN PRINCIPAL ==========

void manejar_worker(t_log* logger, int fd_cliente, pthread_t thread_id) {
    
    // 1. Recibimos el ID del WORKER mediante el handshake
    t_paquete* paquete_id = recibir_paquete(logger, fd_cliente);

    // Validamos si el paquete es nulo o si no coincide en el código de operación
    if (paquete_id == NULL || paquete_id->codigo_operacion != WORKER) {
        log_error(logger, "Error: Se esperaba mensaje WORKER con ID del Worker");
        if (paquete_id != NULL) eliminar_paquete(paquete_id);
        liberar_conexion(logger, fd_cliente);
        return;
    }
    
    int worker_id = recv_valor_numerico(logger, paquete_id);
    eliminar_paquete(paquete_id);

    // 2. Registramos el WORKER con su ID y thread_id
    registrar_worker(logger, fd_cliente, worker_id, thread_id);
    
    // 3. Informamos conexión y cantidad de Workers conectados
    pthread_mutex_lock(&MUTEX_WORKERS);
    int cantidad_workers = list_size(WORKERS_CONECTADOS);
    pthread_mutex_unlock(&MUTEX_WORKERS);
    
    // LOG OBLIGATORIO - CONEXIÓN DE WORKER
    log_info(logger, "## Se conecta el Worker %d - Cantidad total de Workers: %d", worker_id, cantidad_workers);

    // Bucle principal: espera trabajo, toma PCB, ejecuta y envía respuestas

    while (1) {
        // 4. Espera pasivamente por trabajo (Consumidor)
        // Bloquea hasta que SEM_TRABAJO_DISPONIBLE > 0
        sem_wait(&SEM_TRABAJO_DISPONIBLE);

        // 5. Ejecuta el algoritmo de planificación
        pthread_mutex_lock(&MUTEX_COLA_READY);
        t_pcb_query* pcb_a_ejecutar = g_selector_pcb(COLA_READY);
        pthread_mutex_unlock(&MUTEX_COLA_READY);

        if (pcb_a_ejecutar == NULL) {
            // No había nada pese a semáforo, continuar
            continue;
        }

        // 6. Preparamos PCB para ponerlo en ejecución. Pausamos AGING y lo movemos a EXEC

        if (AGING_HABILITADO) { pausar_aging_por_pcb(pcb_a_ejecutar); }

        agregar_pcb_a_exec(pcb_a_ejecutar);

        // 7. Marcamos al WORKER como ocupado

        t_worker_info* wi = ocupar_worker(fd_cliente, pcb_a_ejecutar);

        // 8. Enviamos PCB al WORKER

        // LOG OBLIGATORIO - ENVÍO DE QUERY A WORKER
        log_info(logger, "## Se envía la Query %d (Prioridad: %d) al Worker %d", pcb_a_ejecutar->id_query, pcb_a_ejecutar->prioridad, wi ? wi->worker_id : -1);
        send_pcb(logger, fd_cliente, pcb_a_ejecutar->id_query, pcb_a_ejecutar->path_archivo_query, pcb_a_ejecutar->program_counter);

        // 9. Query en ejecución - Mientras no finalice la query, recibimos mensajes del WORKER

        t_paquete* paquete = NULL;
        bool query_finalizada = false;
        
        while (!query_finalizada) {
            paquete = recibir_paquete(logger, fd_cliente);
            
            if (paquete == NULL) {
                log_error(logger, "Worker se desconectó inesperadamente durante ejecución de Query %d", pcb_a_ejecutar->id_query);
                
                bool worker_debe_terminar = manejar_desconexion_worker(logger, fd_cliente, wi, pcb_a_ejecutar);

                if (worker_debe_terminar) {
                    liberar_conexion(logger, fd_cliente);
                    return;
                } else {
                    break;
                }
            }

            // 9.1 Validamos si recibimos un mensaje de lectura desde el WORKER
            // En ese caso, lo reenviamos al QUERY CONTROL

            if (paquete->codigo_operacion == READ_RESPONSE) {
                // LOG OBLIGATORIO - ENVÍO DE LECTURA DE QUERY A QUERY CONTROL
                log_info(logger, "## Se envía un mensaje de lectura de la Query %d en el Worker %d al Query Control", pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                enviar_paquete(logger, paquete, pcb_a_ejecutar->fd_query_control);
                eliminar_paquete(paquete);
                continue;
            }

            // 9.2 Si no recibimos un READ_RESPONSE, entonces procesamos el resulado recibido

            int resultado = procesar_respuesta_worker(logger, fd_cliente, wi, paquete, pcb_a_ejecutar);

            eliminar_paquete(paquete);

            if (resultado) {
                query_finalizada = true;
            } else {
                query_finalizada = false;
            }
        }
    }
}

// ========== REGISTRAR Y DESREGISTRAR WORKER ==========

void registrar_worker(t_log* logger, int fd_worker, int worker_id, pthread_t thread_id) {
    t_worker_info* wi = malloc(sizeof(t_worker_info));
    wi->worker_id = worker_id;
    wi->fd_worker = fd_worker;
    wi->ocupado = false;
    wi->pcb_actual = NULL;
    wi->thread_id = thread_id;
    pthread_mutex_lock(&MUTEX_WORKERS);
    list_add(WORKERS_CONECTADOS, wi);
    pthread_mutex_unlock(&MUTEX_WORKERS);
    
    log_debug(logger, "Worker ID %d registrado con fd=%d", worker_id, fd_worker);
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

// ========== ADMINISTRAR WORKER ==========

bool manejar_desconexion_worker(t_log* logger, int fd_cliente, t_worker_info* wi, t_pcb_query* pcb) {
    
    int worker_id_guardado = wi ? wi->worker_id : -1;

    // log_error(logger, "Worker se desconectó inesperadamente durante ejecución de Query %d (Worker %d)", pcb ? pcb->id_query : -1, worker_id_guardado);

    if (pcb) {
        notificar_resultado_a_query_control(logger, pcb, "ERROR: Worker desconectado durante ejecución");
        // Movemos la query de EXEC a EXIT
        remover_pcb_de_exec(pcb);
        agregar_pcb_a_exit(pcb);
    }

    // Marcar worker libre y desregistrar
    liberar_worker(wi);
    desregistrar_worker(fd_cliente);

    // Log cantidad de workers restantes
    pthread_mutex_lock(&MUTEX_WORKERS);
    int cantidad_workers = list_size(WORKERS_CONECTADOS);
    pthread_mutex_unlock(&MUTEX_WORKERS);

    // LOG OBLIGATORIO - DESCONEXIÓN DE WORKER
    log_info(logger, "## Se desconecta el Worker %d - Se finaliza la Query %d - Cantidad total de Workers: %d", worker_id_guardado, pcb ? pcb->id_query : -1, cantidad_workers);

    return true;
}

int procesar_respuesta_worker(t_log* logger, int fd_cliente, t_worker_info* wi, t_paquete* paquete, t_pcb_query* pcb) {

    if (!paquete || !pcb) return 1; // nada que hacer -> worker libre

    int op = paquete->codigo_operacion;

    if (op == END) {
        // LOG OBLIGATORIO - FINALIZACIÓN DE QUERY EN WORKER
        log_info(logger, "## Se terminó la Query %d en el Worker %d", pcb->id_query, wi ? wi->worker_id : -1);
        notificar_resultado_a_query_control(logger, pcb, "Query finalizada exitosamente");
        finalizar_query(wi, pcb);
        return 1;
    }

    // Manejamos errores que arroja el STORAGE al WORKER y el WORKER le manda al MASTER
    if (op == OPERATION_ERROR ||
        op == LIMITE_EXCEDIDO ||
        op == FILE_NO_ENCONTRADO ||
        op == FILE_EXISTENTE ||
        op == TAG_EXISTENTE ||
        op == ESPACIO_INSUFICIENTE ||
        op == ESCRITURA_NO_PERMITIDA ||
        op == PATH_NO_ENCONTRADO) {

        // Log según tipo
        switch(op) {
            case LIMITE_EXCEDIDO:
                log_error(logger, "## Query %d: ERROR - Lectura/Escritura fuera de límite (Worker %d)", pcb->id_query, wi ? wi->worker_id : -1);
                break;
            case FILE_NO_ENCONTRADO:
                log_error(logger, "## Query %d: ERROR - File/Tag no encontrado (Worker %d)", pcb->id_query, wi ? wi->worker_id : -1);
                break;
            case FILE_EXISTENTE:
                log_error(logger, "## Query %d: ERROR - File ya existe (Worker %d)", pcb->id_query, wi ? wi->worker_id : -1);
                break;
            case TAG_EXISTENTE:
                log_error(logger, "## Query %d: ERROR - Tag ya existe (Worker %d)", pcb->id_query, wi ? wi->worker_id : -1);
                break;
            case ESPACIO_INSUFICIENTE:
                log_error(logger, "## Query %d: ERROR - Espacio insuficiente en Storage (Worker %d)", pcb->id_query, wi ? wi->worker_id : -1);
                break;
            case ESCRITURA_NO_PERMITIDA:
                log_error(logger, "## Query %d: ERROR - Escritura no permitida (Worker %d)", pcb->id_query, wi ? wi->worker_id : -1);
                break;
            case PATH_NO_ENCONTRADO:
                log_error(logger, "## Query %d: ERROR - Path no encontrado (Worker %d)", pcb->id_query, wi ? wi->worker_id : -1);
                break;
            default:
                log_error(logger, "## Query %d: ERROR - Fallo de operación (op_code=%d) (Worker %d)", pcb->id_query, op, wi ? wi->worker_id : -1);
                break;
        }

        // Notificar resultado de error al QUERY CONTROL
        const char* err_str = storage_error_to_string(op);
        notificar_resultado_a_query_control(logger, pcb, err_str);

        finalizar_query(wi, pcb);
        return 1;
    }

    // Desalojo por prioridad: Worker devuelve PCB con nuevo program_counter
    if (op == PCB) {
        uint32_t nuevo_pc = recv_valor_numerico(logger, paquete);
        
        // LOG OBLIGATORIO - DESALOJO DE QUERY EN WORKER
        log_info(logger, "## Se desaloja la Query %d (Prioridad: %d) del Worker %d - Motivo: PRIORIDAD", pcb->id_query, pcb->prioridad, wi ? wi->worker_id : -1);

        log_debug(logger, "PC actualizado: %u -> %u", pcb->program_counter, nuevo_pc);

        // Actualizar PC en el PCB
        pcb->program_counter = nuevo_pc;

        // Mover la Query de EXEC
        remover_pcb_de_exec(pcb);

        // Mover la Query a READY para replanificar
        pcb->estado = READY;
        pcb->tiempo_ingreso_ready = time(NULL);
        pthread_mutex_lock(&MUTEX_COLA_READY);
        list_add(COLA_READY, pcb);
        pthread_mutex_unlock(&MUTEX_COLA_READY);

        
        // Verificar si debe iniciar aging solo si no hay workers libres
        bool algoritmo_prioridad = (g_selector_pcb == &planificador_prioridad);
        
        if (algoritmo_prioridad && AGING_HABILITADO) {
        
            extern bool existe_worker_libre();
            bool hay_worker_libre = existe_worker_libre();

            if (!hay_worker_libre) {
                log_debug(logger, "Query %d desalojada. Inicia aging ya que no hay Workers libres", pcb->id_query);
                iniciar_aging_por_pcb(pcb);
            } else {
                log_debug(logger, "Query %d desalojada: Hay Worker libre. No inicia aging.", pcb->id_query);
            }
        }

        // Señalizar que hay trabajo disponible (para otros workers)
        sem_post(&SEM_TRABAJO_DISPONIBLE);

        // Este worker queda libre para otra asignación
        if (wi) liberar_worker(wi);

        return 1; // worker quedó libre (no continuar con la query)
    }

    // Por defecto: mensaje inesperado que no deberia llegar acá
    log_warning(logger, "Respuesta inesperada del Worker: op_code = %d (Query %d)", op, pcb->id_query);
    return 1;

}

t_worker_info* ocupar_worker(int fd_worker, t_pcb_query* pcb) {

    t_worker_info* worker = NULL;

    pthread_mutex_lock(&MUTEX_WORKERS);
    for (int i = 0; i < list_size(WORKERS_CONECTADOS); i++) {
        t_worker_info* wi = list_get(WORKERS_CONECTADOS, i);
        if (wi->fd_worker == fd_worker) {
            worker = wi;
            break;
        }
    }
    pthread_mutex_unlock(&MUTEX_WORKERS);

    if (worker) {
        worker->ocupado = true;
        worker->pcb_actual = pcb;
    }

    return worker;
}

void solicitar_desalojo_a_worker(t_log* logger, int fd_worker) {
    // Enviar solo la orden de desalojo. El worker responderá con PCB (pc actualizado)
    send_valor_numerico(logger, fd_worker, DESALOJAR_QUERY, 0);
}

void liberar_worker(t_worker_info* worker) {
    if (!worker) return;
    worker->ocupado = false;
    worker->pcb_actual = NULL;
}

// ========== ADMINISTRAR QUERY EN EJECUCIÓN ==========

void notificar_resultado_a_query_control(t_log* logger, t_pcb_query* pcb, const char* result_str) {
    
    if (!pcb) return;
    
    pthread_mutex_lock(pcb->mutex);
    
    if (pcb->result) {
        free(pcb->result);
        pcb->result = NULL;
    }
    pcb->result = result_str ? strdup(result_str) : NULL;
    pthread_cond_signal(pcb->cond);
    pthread_mutex_unlock(pcb->mutex);
    
    // No mandar respuesta por socket acá: quien creó el PCB (manejar_query_control) enviará el resultado cuando se despierte.
    log_debug(logger, "MASTER notifica a Query %d con resultado: %s", pcb->id_query, pcb->result ? pcb->result : "NULL");
}

void finalizar_query(t_worker_info* wi, t_pcb_query* pcb) {
    // Quitar de EXEC (si estaba)
    remover_pcb_de_exec(pcb);

    // Pasar a EXIT
    agregar_pcb_a_exit(pcb);

    // Cancelar aging si corresponde
    cancelar_aging_por_pcb(pcb);

    // Marcar worker libre
    if (wi) liberar_worker(wi);
}