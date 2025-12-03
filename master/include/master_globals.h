#include <semaphore.h>
#include <pthread.h>
#include <commons/collections/dictionary.h>
#include "master_structures.h"

extern int query_id_counter;
extern pthread_mutex_t mutex_query_id;

extern t_list* COLA_READY; 
extern pthread_mutex_t MUTEX_COLA_READY; 

extern t_list* COLA_EXEC; 
extern pthread_mutex_t MUTEX_COLA_EXEC; 

extern t_list* COLA_EXIT; 
extern pthread_mutex_t MUTEX_COLA_EXIT; 

extern sem_t SEM_TRABAJO_DISPONIBLE; 

extern t_algoritmo_selector g_selector_pcb; 

// Workers conectados y su estado
extern t_list* WORKERS_CONECTADOS;
extern pthread_mutex_t MUTEX_WORKERS;

// Mapeo de FD Query_Control -> PCB para detectar desconexiones
extern t_dictionary* MAP_FD_QC_TO_PCB;
extern pthread_mutex_t MUTEX_MAP_QC;

// Configuración de aging (seteada en main)
extern int TIEMPO_AGING_MS; // intervalo en ms
extern int AGING_HABILITADO; // 1 si AGING o PRIORIDADES están activos