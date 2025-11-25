#ifndef MASTER_STRUCTURES_H
#define MASTER_STRUCTURES_H

#include <stdbool.h>
#include <time.h>
#include <commons/collections/list.h> // Si usas listas de commons
typedef enum {
    READY,
    EXEC,
    EXIT
} t_estado_query;

typedef struct {
    int id_query;
    t_estado_query estado;
    int prioridad;
    int prioridad_original;  // Prioridad inicial antes de aging
    int program_counter;
    char* path_archivo_query;
    pthread_mutex_t* mutex;
    pthread_cond_t* cond;
    char* result;
    int fd_query_control;  // FD del Query_Control para notificar desconexiones
    time_t tiempo_ingreso_ready;  // Timestamp para aging
} t_pcb_query;

// Estructura para mantener información de workers conectados
typedef struct {
    int worker_id;        // ID del worker recibido en el handshake
    int fd_worker;        // File descriptor de la conexión
    bool ocupado;
    t_pcb_query* pcb_actual;  // NULL si está libre, apunta al PCB en ejecución si está ocupado
    pthread_t thread_id;      // ID del thread para poder cancelarlo si se desconecta
} t_worker_info;

typedef t_pcb_query* (*t_algoritmo_selector)(t_list* cola_ready);

#endif // MASTER_STRUCTURES_H

