#include <pthread.h>
extern int query_id_counter;
extern pthread_mutex_t mutex_query_id;

extern t_list* COLA_READY; 
extern pthread_mutex_t MUTEX_COLA_READY; 
extern sem_t SEM_TRABAJO_DISPONIBLE; 

t_algoritmo_selector g_selector_pcb; 