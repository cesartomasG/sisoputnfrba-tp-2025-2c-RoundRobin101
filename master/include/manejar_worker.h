#ifndef MANEJAR_WORKER_H_
#define MANEJAR_WORKER_H_

#include <commons/log.h>
#include <utils/conexiones.h>
#include "master_globals.h"
#include "master_structures.h"

// ========== FUNCIÓN PRINCIPAL ==========
void manejar_worker(t_log* logger, int fd_cliente, pthread_t thread_id);

// ========== REGISTRAR Y DESREGISTRAR WORKER ==========
void registrar_worker(t_log* logger, int fd_worker, int worker_id, pthread_t thread_id);
void desregistrar_worker(int fd_worker);

// ========== ADMINISTRAR WORKER ==========
bool manejar_desconexion_worker(t_log* logger, int fd_cliente, t_worker_info* worker, t_pcb_query* pcb);
int procesar_respuesta_worker(t_log* logger, int fd_cliente, t_worker_info* worker, t_paquete* paquete, t_pcb_query* pcb_a_ejecutar);
t_worker_info* ocupar_worker(int fd_worker, t_pcb_query* pcb);
void solicitar_desalojo_a_worker(t_log* logger, int fd_worker);
void liberar_worker(t_worker_info* worker);

// ========== ADMINISTRAR QUERY EN EJECUCIÓN ==========
void notificar_resultado_a_query_control(t_log* logger, t_pcb_query* pcb, const char* result_str);
void finalizar_query(t_worker_info* worker, t_pcb_query* pcb);

#endif