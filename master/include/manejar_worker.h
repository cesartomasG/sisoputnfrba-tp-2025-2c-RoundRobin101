#ifndef MANEJAR_WORKER_H_
#define MANEJAR_WORKER_H_

#include <commons/log.h>
#include <utils/conexiones.h>
#include "master_globals.h"
#include "master_structures.h"

// Función que se encargará de toda la lógica del cliente worker
void manejar_worker(t_log* logger, int fd_cliente, pthread_t thread_id);

// Helpers para administración de workers
void registrar_worker(t_log* logger, int fd_worker, int worker_id, pthread_t thread_id);
void desregistrar_worker(int fd_worker);

// Solicitud de desalojo
void solicitar_desalojo_a_worker(t_log* logger, int fd_worker);

// Funciones auxiliares
bool manejar_desconexion_worker(t_log* logger, int fd_cliente, t_worker_info* worker, t_pcb_query* pcb);
void notificar_resultado_a_query_control(t_log* logger, t_pcb_query* pcb, const char* result_str);
int procesar_respuesta_worker(t_log* logger, int fd_cliente, t_worker_info* worker, t_paquete* paquete, t_pcb_query* pcb_a_ejecutar);
void liberar_worker(t_worker_info* worker);
void finalizar_query(t_worker_info* worker, t_pcb_query* pcb);

#endif