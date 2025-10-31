#ifndef MASTER_STRUCTURES_H
#define MASTER_STRUCTURES_H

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
    int program_counter;
    char* path_archivo_query;
    pthread_mutex_t* mutex;
    pthread_cond_t* cond;
    char* result;
    // int socket_query_control;
} t_pcb_query;

typedef t_pcb_query* (*t_algoritmo_selector)(t_list* cola_ready);

#endif // MASTER_STRUCTURES_H

