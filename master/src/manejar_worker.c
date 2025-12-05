#include "manejar_worker.h"
#include <utils/protocolo.h>
#include <string.h>
#include "planificador.h"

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

void solicitar_desalojo_a_worker(t_log* logger, int fd_worker) {
    // Enviar solo la orden de desalojo. El worker responderá con PCB (pc actualizado)
    send_valor_numerico(logger, fd_worker, DESALOJAR_QUERY, 0);
}

void manejar_worker(t_log* logger, int fd_cliente, pthread_t thread_id) {
    // Recibir el ID del worker que envía después del handshake
    t_paquete* paquete_id = recibir_paquete(logger, fd_cliente);
    if (paquete_id == NULL || paquete_id->codigo_operacion != WORKER) {
        log_error(logger, "Error: Se esperaba mensaje WORKER con ID del worker");
        if (paquete_id != NULL) eliminar_paquete(paquete_id);
        liberar_conexion(logger, fd_cliente);
        return;
    }
    
    int worker_id = recv_valor_numerico(logger, paquete_id);
    eliminar_paquete(paquete_id);
    
    // Registrar el worker con su ID y thread_id
    registrar_worker(logger, fd_cliente, worker_id, thread_id);
    
    // Log de conexión con cantidad de workers
    pthread_mutex_lock(&MUTEX_WORKERS);
    int cantidad_workers = list_size(WORKERS_CONECTADOS);
    pthread_mutex_unlock(&MUTEX_WORKERS);
    
    log_info(logger, "## Se conecta el Worker %d - Cantidad total de Workers: %d", 
             worker_id, cantidad_workers);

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
    // Pausar aging para este PCB ya que sale de READY
    pausar_aging_por_pcb(pcb_a_ejecutar);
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
        log_info(logger, "## Se envía la Query %d (Prioridad: %d) al Worker %d", 
                 pcb_a_ejecutar->id_query, pcb_a_ejecutar->prioridad, wi ? wi->worker_id : -1);
        
        send_pcb(logger, fd_cliente, 
                 pcb_a_ejecutar->id_query, 
                 pcb_a_ejecutar->path_archivo_query, 
                 pcb_a_ejecutar->program_counter);

        // Loop para recibir mensajes del Worker (puede haber múltiples READ_RESPONSE antes de END/PCB)
        t_paquete* paquete = NULL;
        bool query_finalizada = false;
        
        while (!query_finalizada) {
            paquete = recibir_paquete(logger, fd_cliente);
            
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
                
                // Guardar worker_id ANTES de desregistrar (ya que wi será liberado)
                int worker_id_guardado = wi ? wi->worker_id : -1;
                
                // Marcar worker como desregistrado y cerrar
                if (wi) {
                    wi->ocupado = false;
                    wi->pcb_actual = NULL;
                }
                desregistrar_worker(fd_cliente);
                
                // Log de desconexión con cantidad de workers restantes
                pthread_mutex_lock(&MUTEX_WORKERS);
                int cantidad_workers = list_size(WORKERS_CONECTADOS);
                pthread_mutex_unlock(&MUTEX_WORKERS);
                
                log_info(logger, "## Se desconecta el Worker %d - Se finaliza la Query %d - Cantidad total de Workers: %d", 
                         worker_id_guardado, pcb_a_ejecutar->id_query, cantidad_workers);
                
                liberar_conexion(logger, fd_cliente);
                return; // terminar hilo del worker
            }
            
            // Verificar qué tipo de mensaje recibimos
            if (paquete->codigo_operacion == READ_RESPONSE) {
                // Mensaje intermedio de lectura: reenviarlo al Query_Control
                log_info(logger, "## Se envía un mensaje de lectura de la Query %d en el Worker %d al Query Control", 
                         pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                enviar_paquete(logger, paquete, pcb_a_ejecutar->fd_query_control);
                eliminar_paquete(paquete);
                // Continuar esperando más mensajes
                continue;
            } else if (paquete->codigo_operacion == END || 
                       paquete->codigo_operacion == PCB ||
                       paquete->codigo_operacion == OPERATION_ERROR ||
                       paquete->codigo_operacion == LIMITE_EXCEDIDO ||
                       paquete->codigo_operacion == FILE_NO_ENCONTRADO ||
                       paquete->codigo_operacion == FILE_EXISTENTE ||
                       paquete->codigo_operacion == ESPACIO_INSUFICIENTE ||
                       paquete->codigo_operacion == ESCRITURA_NO_PERMITIDA ||
                       paquete->codigo_operacion == PATH_NO_ENCONTRADO) {
                // Mensaje final: salir del loop para procesar
                query_finalizada = true;
            } else {
                log_warning(logger, "Query %d: Mensaje inesperado del Worker (op_code=%d)", 
                           pcb_a_ejecutar->id_query, paquete->codigo_operacion);
                eliminar_paquete(paquete);
                continue;
            }
        }

        // Verificar qué tipo de respuesta final recibimos
        if (paquete->codigo_operacion == END) {
            // Query finalizó normalmente
            log_info(logger, "## Se terminó la Query %d en el Worker %d", 
                     pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
            
            // TODO: Recibir el resultado final y notificar al Query_Control
            // Por ahora simulamos un resultado exitoso
            pthread_mutex_lock(pcb_a_ejecutar->mutex);
            pcb_a_ejecutar->result = strdup("Query finalizada exitosamente");
            pthread_cond_signal(pcb_a_ejecutar->cond);
            pthread_mutex_unlock(pcb_a_ejecutar->mutex);

            // Remover de EXEC y agregar a EXIT; marcar worker libre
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

            // Cancelar aging ahora que la query pasa a EXIT
            cancelar_aging_por_pcb(pcb_a_ejecutar);

            if (wi) {
                wi->ocupado = false;
                wi->pcb_actual = NULL;
            }
        } else if (paquete->codigo_operacion == OPERATION_ERROR ||
                   paquete->codigo_operacion == LIMITE_EXCEDIDO ||
                   paquete->codigo_operacion == FILE_NO_ENCONTRADO ||
                   paquete->codigo_operacion == FILE_EXISTENTE ||
                   paquete->codigo_operacion == ESPACIO_INSUFICIENTE ||
                   paquete->codigo_operacion == ESCRITURA_NO_PERMITIDA ||
                   paquete->codigo_operacion == PATH_NO_ENCONTRADO
                ) {
            // Query finalizó con error
            switch(paquete->codigo_operacion) {
                case LIMITE_EXCEDIDO:
                    log_error(logger, "## Query %d: ERROR - Lectura/Escritura fuera de límite (Worker %d)", pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                    break;
                case FILE_NO_ENCONTRADO:
                    log_error(logger, "## Query %d: ERROR - File/Tag no encontrado (Worker %d)", pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                    break;
                case FILE_EXISTENTE:
                    log_error(logger, "## Query %d: ERROR - File/Tag ya existe (Worker %d)", pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                    break;
                case ESPACIO_INSUFICIENTE:
                    log_error(logger, "## Query %d: ERROR - Espacio insuficiente en Storage (Worker %d)", pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                    break;
                case ESCRITURA_NO_PERMITIDA:
                    log_error(logger, "## Query %d: ERROR - Escritura no permitida (File:Tag COMMITED) (Worker %d)", pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                    break;
                case PATH_NO_ENCONTRADO:
                    log_error(logger, "## Query %d: ERROR - Path no encontrado (Worker %d)", pcb_a_ejecutar->id_query, wi ? wi->worker_id : -1);
                    break;
                default:
                    log_error(logger, "## Query %d: ERROR - Fallo de operación (op_code=%d) (Worker %d)", pcb_a_ejecutar->id_query, paquete->codigo_operacion, wi ? wi->worker_id : -1);
                    break;
            }

            // Despertar al Query_Control con un marcador simple de error
            pthread_mutex_lock(pcb_a_ejecutar->mutex);
            if (pcb_a_ejecutar->result) free(pcb_a_ejecutar->result);
            pcb_a_ejecutar->result = strdup(storage_error_to_string(paquete->codigo_operacion));
            pthread_cond_signal(pcb_a_ejecutar->cond);
            pthread_mutex_unlock(pcb_a_ejecutar->mutex);

            // Remover de EXEC y agregar a EXIT; marcar worker libre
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

            if (wi) {
                wi->ocupado = false;
                wi->pcb_actual = NULL;
            }
            // Cancelar aging si corresponde
            cancelar_aging_por_pcb(pcb_a_ejecutar);
        } else if (paquete->codigo_operacion == PCB) {
            // Query fue desalojada, el Worker devuelve el PC actualizado
            uint32_t nuevo_pc = recv_valor_numerico(logger, paquete);
            log_info(logger, "## Se desaloja la Query %d (%d) del Worker %d - Motivo: PRIORIDAD", 
                     pcb_a_ejecutar->id_query, pcb_a_ejecutar->prioridad, wi ? wi->worker_id : -1);
            
            log_debug(logger, "PC actualizado: %u -> %u", 
                      pcb_a_ejecutar->program_counter, nuevo_pc);
            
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

            // Reanudar aging para esta PCB si corresponde
            iniciar_aging_por_pcb(pcb_a_ejecutar);

            // Señalizar que hay trabajo disponible para otro Worker
            sem_post(&SEM_TRABAJO_DISPONIBLE);
            // Este worker queda libre para otra asignación
            if (wi) {
                wi->ocupado = false;
                wi->pcb_actual = NULL;
            }
        } else {
            log_warning(logger, "Respuesta inesperada del Worker: op_code=%s", storage_error_to_string(paquete->codigo_operacion));
        }

        eliminar_paquete(paquete);
    } // while
}

