#ifndef STORAGE_FUNCTIONS_H_
#define STORAGE_FUNCTIONS_H_

#include <commons/log.h>
#include <commons/config.h>
#include <limits.h>
#include <stddef.h>
#include <pthread.h>
#include <stdbool.h>

#define SUPERBLOCK_FILE      "superblock.config"
#define BITMAP_FILE          "bitmap.bin"
#define HASH_INDEX_FILE      "blocks_hash_index.config"
#define DIR_PHYSICAL         "physical_blocks/"
#define DIR_FILES            "files/"

/**
 * @brief Inicializa el Storage completo según el flag fresh_start.
 * Si fresh_start es "TRUE", recrea la estructura leyendo los valores del superblock existente.
 * Si es "FALSE", solo monta la estructura ya existente.
 */
int inicializar_storage(char* punto_montaje, char* fresh_start, t_log* logger, int* block_size, int* total_blocks);
char* calcular_md5_bloque(const char* ruta_bloque, size_t block_size);
char* calcular_md5_contenido(const void* contenido, size_t tamanio);
int buscar_bloque_por_md5(const char* punto_montaje, const char* md5_hash, t_log* logger);

// Acceso al bitmap mapeado en memoria (FRESH START=FALSE))
void*  storage_bitmap_ptr(void);
size_t storage_bitmap_bytes(void);

// Sincronización de recursos del FS
void storage_sync_init(void);
void storage_sync_destroy(void);

// Estructura para locks por File:Tag
typedef struct {
    char* key;              // "file:tag" (identificador único)
    pthread_mutex_t mutex;  // mutex específico de este File:Tag
    int ref_count;          // cantidad de threads esperando/usando este lock
} t_file_tag_lock;

// Locks granulares por File:Tag (API principal para handlers)
pthread_mutex_t* storage_acquire_file_tag_lock(const char* file, const char* tag);
void storage_release_file_tag_lock(const char* file, const char* tag, pthread_mutex_t* mutex);

// Locks globales para recursos compartidos (usar según corresponda)
void storage_lock_bitmap(void);
void storage_unlock_bitmap(void);
void storage_lock_hash(void);
void storage_unlock_hash(void);

// Helpers de bitmap (requieren lock_bitmap antes de usar)
void bitmap_set_bit(int block_num);
void bitmap_clear_bit(int block_num);
int bitmap_get_bit(int block_num);
int bitmap_find_first_free(void);

// Metadata de File:Tag
typedef struct {
    int* bloques;       // array de números de bloque
    int cantidad_bloques;
    int tamanio;        // tamaño total en bytes
    // Estado del tag/file: WORK_IN_PROGRESS | COMMITED (string para simplicidad inicial)
    char* estado;
} t_metadata;

t_metadata* metadata_leer(const char* punto_montaje, const char* file, const char* tag, t_log* logger);
int metadata_escribir(const char* punto_montaje, const char* file, const char* tag, t_metadata* meta, t_log* logger);
void metadata_destruir(t_metadata* meta);

// Hash index helpers (bloque_fisico=md5)
int hash_index_set(const char* punto_montaje, int bloque_fisico, const char* md5_hash, t_log* logger); // crea o reemplaza entrada
int hash_index_remove(const char* punto_montaje, int bloque_fisico, t_log* logger); // elimina entrada si existe

// Consulta de nlink del bloque físico (devuelve st_nlink o -1 si falla)
int physical_block_nlink(const char* punto_montaje, int bloque_fisico, t_log* logger);

// MD5 de buffer completo (block_size fijo)
char* calcular_md5_buffer_completo(const void* buffer, size_t block_size);

// Paths helpers
void ruta_bloque_fisico(char* dest, size_t dest_len, const char* punto_montaje, int bloque_fisico);
void ruta_bloque_logico(char* dest, size_t dest_len, const char* punto_montaje, const char* file, const char* tag, int bloque_logico);

// Validación de nombres
bool validar_nombre(const char* nombre, t_log* logger);

#endif /* STORAGE_FUNCTIONS_H_ */
