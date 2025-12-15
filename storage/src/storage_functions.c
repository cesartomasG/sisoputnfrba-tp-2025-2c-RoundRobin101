#define _GNU_SOURCE
#include "storage_functions.h"
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <commons/crypto.h>
#include <commons/collections/dictionary.h>
#include <commons/string.h>
#include <sys/mman.h>

// ============================================================
// Globals del bitmap (simple cache en proceso Storage)
// ============================================================
static void*  g_bitmap_ptr   = NULL;     // puntero mmapeado
static size_t g_bitmap_bytes = 0;        // tamaño en bytes

// Mutexes globales
static pthread_mutex_t g_mutex_bitmap;  // acceso al bitmap
static pthread_mutex_t g_mutex_hash;    // acceso al hash index

// ============================================================
// Sistema de locks granulares por File:Tag
// ============================================================
static pthread_mutex_t g_mutex_locks_table = PTHREAD_MUTEX_INITIALIZER;
static t_dictionary* g_file_tag_locks = NULL;

// Helper interno: liberar un lock entry completo
static void _destroy_file_tag_lock(void* lock_entry_ptr) {
    if (!lock_entry_ptr) return;
    t_file_tag_lock* entry = (t_file_tag_lock*)lock_entry_ptr;
    pthread_mutex_destroy(&entry->mutex);
    // `entry->key` is owned by the dictionary keys; the dictionary's destroy
    // routine will free the stored key when removing entries. Only free the
    // value struct here.
    free(entry->key);
    free(entry);
}

// Init/destroy de sincronización
void storage_sync_init(void) {
    pthread_mutex_init(&g_mutex_bitmap, NULL);
    pthread_mutex_init(&g_mutex_hash, NULL);
    
    // Inicializar tabla de locks por File:Tag
    pthread_mutex_lock(&g_mutex_locks_table);
    if (!g_file_tag_locks) {
        g_file_tag_locks = dictionary_create();
    }
    pthread_mutex_unlock(&g_mutex_locks_table);
}

void storage_sync_destroy(void) {
    pthread_mutex_destroy(&g_mutex_bitmap);
    pthread_mutex_destroy(&g_mutex_hash);
    
    // Destruir tabla de locks
    pthread_mutex_lock(&g_mutex_locks_table);
    if (g_file_tag_locks) {
        dictionary_destroy_and_destroy_elements(g_file_tag_locks, _destroy_file_tag_lock);
        g_file_tag_locks = NULL;
    }
    pthread_mutex_unlock(&g_mutex_locks_table);
    
    if (g_bitmap_ptr) {
        munmap(g_bitmap_ptr, g_bitmap_bytes);
        g_bitmap_ptr = NULL;
        g_bitmap_bytes = 0;
    }
}

// ============================================================
// API de locks granulares por File:Tag
// ============================================================

/**
 * @brief Adquiere un lock exclusivo para un File:Tag específico.
 * 
 * Crea el lock dinámicamente si no existe. Es thread-safe y permite
 * que múltiples operaciones a diferentes File:Tag se ejecuten en paralelo.
 * 
 * @param file Nombre del archivo
 * @param tag Nombre del tag
 * @return pthread_mutex_t* Puntero al mutex adquirido (necesario para release)
 */
pthread_mutex_t* storage_acquire_file_tag_lock(const char* file, const char* tag) {
    char* key = string_from_format("%s:%s", file, tag);
    
    pthread_mutex_lock(&g_mutex_locks_table);
    
    t_file_tag_lock* lock_entry = dictionary_get(g_file_tag_locks, key);
    
    if (!lock_entry) {
        // Crear nuevo lock para este File:Tag
        lock_entry = malloc(sizeof(t_file_tag_lock));
        // Adoptar el `key` generado como la clave guardada en la tabla y
        // como miembro del entry. La diccionario liberará esa clave al
        // destruirse, así que NO debemos liberarla aquí.
        lock_entry->key = strdup(key); // ownership transferred to dictionary
        pthread_mutex_init(&lock_entry->mutex, NULL);
        lock_entry->ref_count = 0;
        dictionary_put(g_file_tag_locks, lock_entry->key, lock_entry);
        // key = NULL; // indicamos que ya no debemos liberar el temporal
    }
    
    lock_entry->ref_count++;
    pthread_mutex_t* file_tag_mutex = &lock_entry->mutex;
    
    pthread_mutex_unlock(&g_mutex_locks_table);
    
    // Ahora adquirir el lock específico del File:Tag (fuera del lock de la tabla)
    pthread_mutex_lock(file_tag_mutex);
    
    // liberar el string temporal si quedó sin usar (caso en que ya existía el entry)
    if (key) free(key);
    return file_tag_mutex;
}

/**
 * @brief Libera un lock de File:Tag previamente adquirido.
 * 
 * Decrementa el ref_count y destruye el lock si nadie más lo está usando.
 * Debe llamarse con el mismo file/tag que se pasó a acquire.
 * 
 * @param file Nombre del archivo
 * @param tag Nombre del tag
 * @param mutex Puntero al mutex retornado por acquire
 */
void storage_release_file_tag_lock(const char* file, const char* tag, pthread_mutex_t* mutex) {
    // Primero liberar el lock del File:Tag
    pthread_mutex_unlock(mutex);
    
    char* key = string_from_format("%s:%s", file, tag);
    
    pthread_mutex_lock(&g_mutex_locks_table);
    
    t_file_tag_lock* lock_entry = dictionary_get(g_file_tag_locks, key);
    if (lock_entry) {
        lock_entry->ref_count--;
        
        // Cleanup: si nadie más usa este lock, destruirlo para liberar memoria
        if (lock_entry->ref_count == 0) {
            dictionary_remove(g_file_tag_locks, key);
            _destroy_file_tag_lock(lock_entry);
        }
    }
    
    pthread_mutex_unlock(&g_mutex_locks_table);
    free(key);
}

// ============================================================
// Lock helpers globales (para bitmap, hash, etc)
// ============================================================

void storage_lock_bitmap(void) { pthread_mutex_lock(&g_mutex_bitmap); }
void storage_unlock_bitmap(void){ pthread_mutex_unlock(&g_mutex_bitmap); }
void storage_lock_hash(void)   { pthread_mutex_lock(&g_mutex_hash); }
void storage_unlock_hash(void) { pthread_mutex_unlock(&g_mutex_hash); }

void* storage_bitmap_ptr(void) { return g_bitmap_ptr; }
size_t storage_bitmap_bytes(void) { return g_bitmap_bytes; }

// ============================================================
// Helpers de bitmap

void bitmap_set_bit(int block_num) {
    if (!g_bitmap_ptr) return;

    int byte_index = block_num / 8;
    int bit_offset = block_num % 8;
    unsigned char* bitmap = (unsigned char*)g_bitmap_ptr;

    bitmap[byte_index] |= (1 << bit_offset);

    // asegurar persistencia inmediata del bitmap
    msync(g_bitmap_ptr, g_bitmap_bytes, MS_SYNC);
}

void bitmap_clear_bit(int block_num) {
    if (!g_bitmap_ptr) return;

    int byte_index = block_num / 8;
    int bit_offset = block_num % 8;
    unsigned char* bitmap = (unsigned char*)g_bitmap_ptr;

    bitmap[byte_index] &= ~(1 << bit_offset);

    // asegurar persistencia inmediata del bitmap
    msync(g_bitmap_ptr, g_bitmap_bytes, MS_SYNC);
}

int bitmap_get_bit(int block_num) {
    if (!g_bitmap_ptr) return -1;
    int byte_index = block_num / 8;
    int bit_offset = block_num % 8;
    unsigned char* bitmap = (unsigned char*)g_bitmap_ptr;
    return (bitmap[byte_index] & (1 << bit_offset)) ? 1 : 0;
}

int bitmap_find_first_free(void) {
    if (!g_bitmap_ptr) return -1;
    int total_bits = (int)(g_bitmap_bytes * 8);
    for (int i = 0; i < total_bits; i++) {
        int bit = bitmap_get_bit(i);
        if (bit == 0) return i;
    }
    return -1;
}

// ============================================================
// Metadata de File:Tag

t_metadata* metadata_leer(const char* punto_montaje, const char* file, const char* tag, t_log* logger) {
    
    char ruta_metadata[PATH_MAX];
    snprintf(ruta_metadata, sizeof(ruta_metadata), "%s/%s/%s/%s/metadata.config", punto_montaje, DIR_FILES, file, tag);
    
    t_config* config = config_create(ruta_metadata);
    if (!config) {
        log_error(logger, "No se pudo leer metadata de %s:%s", file, tag);
        return NULL;
    }
    
    t_metadata* meta = malloc(sizeof(t_metadata));

    if (!meta) {
        config_destroy(config);
        return NULL;
    }
    
    meta->tamanio = 0;
    meta->estado = NULL;
    meta->cantidad_bloques = 0;
    meta->bloques = NULL;

    // Leer TAMANIO
    if (config_has_property(config, "TAMANIO")) {
        meta->tamanio = config_get_int_value(config, "TAMANIO");
    }

    // Leer ESTADO
    if (config_has_property(config, "ESTADO")) {
        char* estado_cfg = config_get_string_value(config, "ESTADO");
        meta->estado = strdup(estado_cfg);
        if (!meta->estado) goto error;
    } else {
        meta->estado = strdup("WORK_IN_PROGRESS");
        if (!meta->estado) goto error;
    }
    
    // Leer BLOQUES (formato: BLOQUES=[1,2,3] o BLOQUES=[])
    if (config_has_property(config, "BLOQUES")) {
        char* bloques_str = config_get_string_value(config, "BLOQUES");
        char** bloques_array = string_get_string_as_array(bloques_str);

        if (!bloques_array) goto error;
        
        // Contar cantidad de bloques
        int count = 0;
        while (bloques_array[count] != NULL) count++;
        
        meta->cantidad_bloques = count;
        if (count > 0) {
            meta->bloques = malloc(sizeof(int) * count);

            if (!meta->bloques) {
                // liberar bloques_array antes de error
                string_iterate_lines(bloques_array, (void*)free);
                free(bloques_array);
                goto error;
            }

            for (int i = 0; i < count; i++) {
                meta->bloques[i] = atoi(bloques_array[i]);
            }
        }
        
        string_iterate_lines(bloques_array, (void*)free);
        free(bloques_array);
    }
    
    config_destroy(config);
    return meta;

    error:
    // Limpieza completa
    if (meta) {
        free(meta->estado);
        free(meta->bloques);
        free(meta);
    }
    config_destroy(config);

    log_error(logger, "Error al deserializar metadata de %s:%s", file, tag);
    return NULL;
}

int metadata_escribir(const char* punto_montaje, const char* file, const char* tag, t_metadata* meta, t_log* logger) {
    char ruta_metadata[PATH_MAX];
    snprintf(ruta_metadata, sizeof(ruta_metadata), "%s/%s/%s/%s/metadata.config", 
             punto_montaje, DIR_FILES, file, tag);
    
    FILE* f = fopen(ruta_metadata, "w");
    if (!f) {
        log_error(logger, "No se pudo escribir metadata de %s:%s", file, tag);
        return -1;
    }
    
    // Escribir BLOQUES
    fprintf(f, "BLOQUES=[");
    for (int i = 0; i < meta->cantidad_bloques; i++) {
        fprintf(f, "%d", meta->bloques[i]);
        if (i < meta->cantidad_bloques - 1) {
            fprintf(f, ",");
        }
    }
    fprintf(f, "]\n");
    
    // Escribir TAMANIO
    fprintf(f, "TAMANIO=%d\n", meta->tamanio);
    // Escribir ESTADO
    if (meta->estado) {
        fprintf(f, "ESTADO=%s\n", meta->estado);
    }
    
    fclose(f);
    return 0;
}

void metadata_destruir(t_metadata* meta) {
    if (!meta) return;
    if (meta->bloques) free(meta->bloques);
    if (meta->estado) free(meta->estado);
    free(meta);
}

char* calcular_md5_bloque(const char* ruta_bloque, size_t block_size) {
    int fd = open(ruta_bloque, O_RDONLY);
    if (fd == -1) {
        fprintf(stderr, "Error abriendo %s: %s\n", ruta_bloque, strerror(errno));
        return NULL;
    }

    char* buffer = malloc(block_size);
    if (!buffer) {
        close(fd);
        fprintf(stderr, "No hay memoria para leer bloque\n");
        return NULL;
    }

    ssize_t leidos = read(fd, buffer, block_size);
    close(fd);
    if (leidos != (ssize_t)block_size) {
        fprintf(stderr, "Lectura incompleta del bloque en '%s' (esperaba %zu, leí %zd): %s\n", 
                ruta_bloque, block_size, leidos, leidos < 0 ? strerror(errno) : "EOF");
        free(buffer);
        return NULL;
    }

    char* md5_hex = crypto_md5(buffer, block_size);
    free(buffer);

    return md5_hex; // el caller hace free()
}


char* calcular_md5_contenido(const void* contenido, size_t tamanio) {
    if (!contenido || tamanio == 0) {
        return NULL;
    }
    return crypto_md5((char*)contenido, tamanio);
}

char* calcular_md5_buffer_completo(const void* buffer, size_t block_size) {
    if (!buffer || block_size == 0) return NULL;
    return crypto_md5((char*)buffer, block_size);
}


int buscar_bloque_por_md5(const char* punto_montaje, const char* md5_hash, t_log* logger) {
    if (!md5_hash) {
        return -1;
    }
    
    char ruta_hash[PATH_MAX];
    snprintf(ruta_hash, sizeof(ruta_hash), "%s/%s", punto_montaje, HASH_INDEX_FILE);
    
    FILE* hash_file = fopen(ruta_hash, "r");
    if (!hash_file) {
        return -1;
    }
    
    char linea[512];
    int bloque_encontrado = -1;
    
    while (fgets(linea, sizeof(linea), hash_file)) {
        // Formato: bloque_fisico=hash
        int bloque;
        char hash[128];
        if (sscanf(linea, "%d=%127s", &bloque, hash) == 2) {
            if (strcmp(hash, md5_hash) == 0) {
                bloque_encontrado = bloque;
                break;
            }
        }
    }
    
    fclose(hash_file);
    return bloque_encontrado;
}

// ------------------------------------------------------------
// Hash index helpers
// Formato esperado: una línea por bloque físico "<n>=<md5>".
// Para reemplazar: leer todo, modificar en memoria y reescribir.
// ------------------------------------------------------------
static int cargar_hash_index(const char* punto_montaje, t_log* logger, int** bloques, char*** hashes, int* count) {
    char ruta[PATH_MAX];
    snprintf(ruta, sizeof(ruta), "%s/%s", punto_montaje, HASH_INDEX_FILE);
    FILE* f = fopen(ruta, "r");
    if (!f) { *count = 0; return 0; }
    char linea[512];
    int cap = 16; int used = 0;
    *bloques = malloc(sizeof(int)*cap);
    *hashes = malloc(sizeof(char*)*cap);
    while (fgets(linea, sizeof(linea), f)) {
        int b; char h[128];
        if (sscanf(linea, "%d=%127s", &b, h) == 2) {
            if (used == cap) {
                cap *= 2;
                *bloques = realloc(*bloques, sizeof(int)*cap);
                *hashes = realloc(*hashes, sizeof(char*)*cap);
            }
            (*bloques)[used] = b;
            (*hashes)[used] = strdup(h);
            used++;
        }
    }
    fclose(f);
    *count = used;
    return 0;
}

static void liberar_hash_index_temp(int* bloques, char** hashes, int count) {
    if (!bloques || !hashes) return;
    for (int i=0;i<count;i++) free(hashes[i]);
    free(bloques); free(hashes);
}

static int escribir_hash_index(const char* punto_montaje, t_log* logger, int* bloques, char** hashes, int count) {
    char ruta[PATH_MAX];
    snprintf(ruta, sizeof(ruta), "%s/%s", punto_montaje, HASH_INDEX_FILE);
    FILE* f = fopen(ruta, "w");
    if (!f) {
        log_error(logger, "No se pudo abrir hash index para escribir: %s", ruta);
        return -1;
    }
    for (int i=0;i<count;i++) fprintf(f, "%d=%s\n", bloques[i], hashes[i]);
    fclose(f);
    return 0;
}

int hash_index_set(const char* punto_montaje, int bloque_fisico, const char* md5_hash, t_log* logger) {
    if (!md5_hash) return -1;
    int* bloques=NULL; char** hashes=NULL; int count=0;
    cargar_hash_index(punto_montaje, logger, &bloques, &hashes, &count);
    bool replaced=false;
    for (int i=0;i<count;i++) {
        if (bloques[i]==bloque_fisico) { free(hashes[i]); hashes[i]=strdup(md5_hash); replaced=true; break; }
    }
    if (!replaced) {
        bloques = realloc(bloques, sizeof(int)*(count+1));
        hashes = realloc(hashes, sizeof(char*)*(count+1));
        bloques[count]=bloque_fisico;
        hashes[count]=strdup(md5_hash);
        count++;
    }
    int r = escribir_hash_index(punto_montaje, logger, bloques, hashes, count);
    liberar_hash_index_temp(bloques, hashes, count);
    return r;
}

int hash_index_remove(const char* punto_montaje, int bloque_fisico, t_log* logger) {
    int* bloques=NULL; char** hashes=NULL; int count=0;
    cargar_hash_index(punto_montaje, logger, &bloques, &hashes, &count);
    // Rehacer la compactación asegurando que no quedan duplicados:
    int write_count = 0;
    for (int i = 0; i < count; i++) {
        if (bloques[i] == bloque_fisico) {
            // entrada eliminada: ya liberada antes, marcar NULL
            if (hashes[i]) { free(hashes[i]); hashes[i] = NULL; }
            continue;
        }
        if (write_count != i) {
            bloques[write_count] = bloques[i];
            hashes[write_count] = hashes[i];
            // evitar que la misma referencia permanezca en la posición origen
            hashes[i] = NULL;
        } else {
            // mismo índice, nada que mover
        }
        write_count++;
    }

    int r = escribir_hash_index(punto_montaje, logger, bloques, hashes, write_count);

    // Liberar cada cadena que quede (cada strdup) exactamente una vez.
    for (int i = 0; i < count; i++) {
        if (hashes[i] != NULL) {
            free(hashes[i]);
            hashes[i] = NULL;
        }
    }

    free(bloques);
    free(hashes);
    return r;


}

int physical_block_nlink(const char* punto_montaje, int bloque_fisico, t_log* logger) {
    char ruta[PATH_MAX];
    snprintf(ruta, sizeof(ruta), "%s/%sblock%04d.dat", punto_montaje, DIR_PHYSICAL, bloque_fisico);
    struct stat st;
    if (stat(ruta, &st)==-1) {
        log_warning(logger, "stat fallo en bloque fisico %d: %s", bloque_fisico, strerror(errno));
        return -1;
    }
    return (int)st.st_nlink;
}

void ruta_bloque_fisico(char* dest, size_t dest_len, const char* punto_montaje, int bloque_fisico) {
    // Compat legacy API (mantener firmas usadas). Si excede dest_len, se trunca pero ya no tenemos paths > PATH_MAX diseñados.
    snprintf(dest, dest_len, "%s/%sblock%04d.dat", punto_montaje, DIR_PHYSICAL, bloque_fisico);
}


void ruta_bloque_logico(char* dest, size_t dest_len, const char* punto_montaje, const char* file, const char* tag, int bloque_logico) {
    snprintf(dest, dest_len, "%s/%s/%s/%s/logical_blocks/%06d.dat", punto_montaje, DIR_FILES, file, tag, bloque_logico);
}

// ------------------------------------------------------------
// Validación de nombres de file/tag
// ------------------------------------------------------------
bool validar_nombre(const char* nombre, t_log* logger) {
    if (!nombre || strlen(nombre) == 0) {
        log_error(logger, "Nombre vacío o NULL");
        return false;
    }
    
    // Rechazar . y ..
    if (strcmp(nombre, ".") == 0 || strcmp(nombre, "..") == 0) {
        log_error(logger, "Nombre inválido: %s", nombre);
        return false;
    }
    
    // Rechazar nombres con /
    if (strchr(nombre, '/') != NULL) {
        log_error(logger, "Nombre contiene caracteres inválidos '/': %s", nombre);
        return false;
    }
    
    // Validar longitud máxima
    if (strlen(nombre) > 255) {
        log_error(logger, "Nombre demasiado largo: %zu caracteres (máx: 255)", strlen(nombre));
        return false;
    }
    
    return true;
}


// ------------------------------------------------------------
// Elimina recursivamente un directorio SIN borrar el superblock.
// ------------------------------------------------------------
static int eliminar_directorio_sin_superblock(const char* path, t_log* logger) {
    DIR* dir = opendir(path);
    if (!dir) {
        if (errno == ENOENT) return 0;
        log_error(logger, "No se pudo abrir '%s': %s", path, strerror(errno));
        return -1;
    }

    struct dirent* entry;
    char ruta[PATH_MAX];

    while ((entry = readdir(dir)) != NULL) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;

        snprintf(ruta, sizeof(ruta), "%s/%s", path, entry->d_name);

        if (!strcmp(entry->d_name, SUPERBLOCK_FILE))
            continue; // conservar el superblock

        struct stat st;
        if (stat(ruta, &st) == -1) continue;

        if (S_ISDIR(st.st_mode)) {
            eliminar_directorio_sin_superblock(ruta, logger);
            rmdir(ruta);
        } else {
            unlink(ruta);
        }
    }

    closedir(dir);
    return 0;
}

// ------------------------------------------------------------
// Crea toda la estructura del Storage con valores dados.
// ------------------------------------------------------------
static int crear_estructura_nueva(char* base_path, t_log* logger, int block_size, int total_blocks) {
    char ruta[PATH_MAX]; // se mantiene para componentes simples

    // Crear subdirectorios
    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, DIR_PHYSICAL);
    mkdir(ruta, 0777);
    log_trace(logger, "Directorio creado: %s", ruta);

    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, DIR_FILES);
    mkdir(ruta, 0777);
    log_trace(logger, "Directorio creado: %s", ruta);

    // Crear bitmap.bin
    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, BITMAP_FILE);
    int bitmap_fd = open(ruta, O_CREAT | O_RDWR | O_TRUNC, 0666);
    if (bitmap_fd == -1) {
        log_error(logger, "Error creando '%s': %s", ruta, strerror(errno));
        return -1;
    }

    size_t bitmap_bytes = total_blocks / 8;
    char* buffer = calloc(bitmap_bytes, 1);
    if (!buffer) {
        log_error(logger, "Error reservando memoria para bitmap");
        close(bitmap_fd);
        return -1;
    }

    write(bitmap_fd, buffer, bitmap_bytes);
    free(buffer);
    close(bitmap_fd);
    log_trace(logger, "Bitmap creado (%zu bytes)", bitmap_bytes);

    // Crear hash index vacío
    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, HASH_INDEX_FILE);
    FILE* hash = fopen(ruta, "w");
    if (hash) fclose(hash);
    log_trace(logger, "Archivo creado: %s", ruta);

    // Crear bloques físicos
    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, DIR_PHYSICAL);
    for (int i = 0; i < total_blocks; i++) {
        char* block_path = NULL;
        if (asprintf(&block_path, "%s/block%04d.dat", ruta, i) < 0 || !block_path) {
            log_error(logger, "Error armando ruta de bloque fisico %d", i);
            return -1;
        }
        int fd = open(block_path, O_CREAT | O_RDWR | O_TRUNC, 0666);
        if (fd == -1) {
            log_error(logger, "Error creando bloque '%s': %s", block_path, strerror(errno));
            free(block_path);
            return -1;
        }
        ftruncate(fd, block_size);
        close(fd);
        free(block_path);
    }
    log_trace(logger, "Bloques físicos inicializados (%d bloques de %d bytes)", total_blocks, block_size);

    
    // ============================================================
    // CREACIÓN DEL initial_file:BASE
    // ============================================================

    // 1. Llenar bloque físico 0 con '0'
    char ruta_bloque0[PATH_MAX];
    snprintf(ruta_bloque0, sizeof(ruta_bloque0), "%s/%s/block%04d.dat", base_path, DIR_PHYSICAL, 0);
    int fd0 = open(ruta_bloque0, O_RDWR);
    if (fd0 == -1) {
        log_error(logger, "Error abriendo bloque 0: %s", strerror(errno));
        return -1;
    }
    char* relleno = malloc(block_size);
    memset(relleno, '0', block_size);
    write(fd0, relleno, block_size);
    free(relleno);
    close(fd0);
    log_trace(logger, "Bloque 0 inicializado con '0'");

    // 2. Marcar bloque 0 en el bitmap
    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, BITMAP_FILE);
    bitmap_fd = open(ruta, O_RDWR);
    unsigned char byte0;
    read(bitmap_fd, &byte0, 1);
    byte0 |= 1 << 0; // set bit 0
    lseek(bitmap_fd, 0, SEEK_SET);
    write(bitmap_fd, &byte0, 1);
    close(bitmap_fd);
    log_trace(logger, "Bitmap actualizado: bloque 0 ocupado");

    // 3. Crear estructura de directorios lógica
    char *ruta_initial=NULL, *ruta_base=NULL, *ruta_logical=NULL;
    if (asprintf(&ruta_initial, "%s/%s/%s", base_path, DIR_FILES, "initial_file") < 0) ruta_initial=NULL;
    if (ruta_initial && asprintf(&ruta_base, "%s/%s", ruta_initial, "BASE") < 0) ruta_base=NULL;
    if (ruta_base && asprintf(&ruta_logical, "%s/%s", ruta_base, "logical_blocks") < 0) ruta_logical=NULL;
    if (!ruta_initial || !ruta_base || !ruta_logical) {
        free(ruta_initial); free(ruta_base); free(ruta_logical);
        log_error(logger, "Fallo alloc rutas iniciales");
        return -1;
    }
    mkdir(ruta_initial, 0777);
    mkdir(ruta_base, 0777);
    mkdir(ruta_logical, 0777);
    log_trace(logger, "Estructura lógica creada para initial_file:BASE");

    // 4. Crear hard link bloque físico -> bloque lógico
    char* ruta_logico0 = NULL;
    if (asprintf(&ruta_logico0, "%s/000000.dat", ruta_logical) < 0) ruta_logico0=NULL;
    if (!ruta_logico0) {
        log_error(logger, "Fallo alloc ruta_logico0");
        free(ruta_initial); free(ruta_base); free(ruta_logical);
        return -1;
    }
    if (link(ruta_bloque0, ruta_logico0) == -1) {
        log_error(logger, "Error creando hard link: %s", strerror(errno));
        free(ruta_initial); free(ruta_base); free(ruta_logical); free(ruta_logico0);
        return -1;
    }
    log_trace(logger, "Hard link creado: %s -> %s", ruta_logico0, ruta_bloque0);

    // 5. Crear metadata.config
    char* ruta_metadata = NULL;
    if (asprintf(&ruta_metadata, "%s/metadata.config", ruta_base) < 0) ruta_metadata=NULL;
    FILE* metadata = ruta_metadata ? fopen(ruta_metadata, "w") : NULL;
    if (metadata) {
        fprintf(metadata, "BLOQUES=[0]\n");
        fprintf(metadata, "TAMANIO=%d\n", block_size);
        fprintf(metadata, "ESTADO=COMMITED\n");
        fclose(metadata);
        log_trace(logger, "metadata.config creado");
    }

    // 6. Actualizar hash index (MD5 real del bloque 0)
    // Calcular MD5 del bloque 0
    char* md5_hex = calcular_md5_bloque(ruta_bloque0, block_size);
    if (!md5_hex) {
        log_error(logger, "No se pudo calcular MD5 del bloque 0");
    } else {
        // Escribir en el HASH_INDEX_FILE
        snprintf(ruta, sizeof(ruta), "%s/%s", base_path, HASH_INDEX_FILE);
        hash = fopen(ruta, "a");
        if (!hash) {
            log_error(logger, "Error abriendo %s para escribir hash: %s", ruta, strerror(errno));
            free(md5_hex);
        }

        fprintf(hash, "0=%s\n", md5_hex);
        fclose(hash);
        log_trace(logger, "Hash index actualizado para bloque 0: %s", md5_hex);
        free(md5_hex);
    }

    free(ruta_initial); free(ruta_base); free(ruta_logical); free(ruta_logico0); free(ruta_metadata);
    return 0;
}

// ------------------------------------------------------------
// Lee block_size y total_blocks desde el superblock.config.
// ------------------------------------------------------------
static int leer_superblock(const char* base_path, int* block_size, int* total_blocks, t_log* logger) {
    char ruta[PATH_MAX];
    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, SUPERBLOCK_FILE);
    log_debug(logger, "RUTA GENERADA: '%s'", ruta);

    t_config* sb = config_create(ruta);
    if (!sb) {
        log_error(logger, "No se pudo abrir '%s'", ruta);
        return -1;
    }

    *block_size = config_get_int_value(sb, "BLOCK_SIZE");
    int fs_size = config_get_int_value(sb, "FS_SIZE");

    // Evitar división por cero
    if (*block_size <= 0) {
        log_error(logger, "BLOCK_SIZE inválido (%d). Debe ser mayor que 0.", *block_size);
        config_destroy(sb);
        return -1;
    }
    
    if (fs_size <= 0) {
        log_error(logger, "FS_SIZE inválido (%d). Debe ser mayor que 0.", fs_size);
        config_destroy(sb);
        return -1;
    }
    
    if (fs_size % (*block_size) != 0) {
        log_warning(logger, "FS_SIZE (%d) no es múltiplo de BLOCK_SIZE (%d). Se truncará.", fs_size, *block_size);
    }

    *total_blocks = fs_size / (*block_size);

    if (*total_blocks <= 0) {
        log_error(logger, "Total de bloques inválido (%d). FS_SIZE debe ser mayor que BLOCK_SIZE.", *total_blocks);
        config_destroy(sb);
        return -1;
    }

    log_trace(logger, "Superblock leído: FS_SIZE=%d, BLOCK_SIZE=%d, TOTAL_BLOCKS=%d", fs_size, *block_size, *total_blocks);
    config_destroy(sb);
    return 0;
}

// ------------------------------------------------------------
// Inicializa o monta el storage según fresh_start.
// ------------------------------------------------------------
int inicializar_storage(char* punto_montaje, char* fresh_start, t_log* logger, int* block_size, int* total_blocks) {
    if (leer_superblock(punto_montaje, block_size, total_blocks, logger) == -1) {
        return -1;
    }

    if (strcmp(fresh_start, "TRUE") == 0) {
        log_trace(logger, "FRESH_START=TRUE → recreando estructura con valores del superblock");

        if (eliminar_directorio_sin_superblock(punto_montaje, logger) == -1)
            return -1;

        if (crear_estructura_nueva(punto_montaje, logger, *block_size, *total_blocks) == -1)
            return -1;

        // Mapear el bitmap recién creado
        char ruta_bitmap[PATH_MAX];
        snprintf(ruta_bitmap, sizeof(ruta_bitmap), "%s/%s", punto_montaje, BITMAP_FILE);
        int bitmap_fd = open(ruta_bitmap, O_RDWR);
        if (bitmap_fd == -1) {
            log_error(logger, "No se pudo abrir bitmap recién creado '%s': %s", ruta_bitmap, strerror(errno));
            return -1;
        }

        size_t bitmap_bytes = (*total_blocks) / 8;
        if (bitmap_bytes == 0) {
            log_error(logger, "Tamaño de bitmap calculado en 0 (total_blocks=%d)", *total_blocks);
            close(bitmap_fd);
            return -1;
        }

        void* bitmap_memoria = mmap(NULL, bitmap_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, bitmap_fd, 0);
        if (bitmap_memoria == MAP_FAILED) {
            log_error(logger, "Fallo mmap del bitmap en FRESH_START: %s", strerror(errno));
            close(bitmap_fd);
            return -1;
        }
        close(bitmap_fd);

        g_bitmap_ptr = bitmap_memoria;
        g_bitmap_bytes = bitmap_bytes;
        log_trace(logger, "Bitmap recién creado mapeado a memoria (ptr=%p, bytes=%zu)", g_bitmap_ptr, g_bitmap_bytes);

    } else {
        log_trace(logger, "FRESH_START=FALSE → montando estructura existente");

        // 1. Abrir el archivo bitmap existente
        char ruta_bitmap[PATH_MAX];
        snprintf(ruta_bitmap, sizeof(ruta_bitmap), "%s/%s", punto_montaje, BITMAP_FILE);
        int bitmap_fd = open(ruta_bitmap, O_RDWR);
        if (bitmap_fd == -1) {
            log_error(logger, "No se pudo abrir bitmap '%s': %s", ruta_bitmap, strerror(errno));
            return -1;
        }

        // 2. Calcular el tamaño (división entera; asumimos total_blocks múltiplo de 8)
        size_t bitmap_bytes = (*total_blocks) / 8;
        if (bitmap_bytes == 0) {
            log_error(logger, "Tamaño de bitmap calculado en 0 (total_blocks=%d)", *total_blocks);
            close(bitmap_fd);
            return -1;
        }

        // 3. Mapear a memoria
        void* bitmap_memoria = mmap(NULL, bitmap_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, bitmap_fd, 0);
        if (bitmap_memoria == MAP_FAILED) {
            log_error(logger, "Fallo mmap del bitmap: %s", strerror(errno));
            close(bitmap_fd);
            return -1;
        }
        close(bitmap_fd);

        // 4. Guardar en globals
        g_bitmap_ptr = bitmap_memoria;
        g_bitmap_bytes = bitmap_bytes;
        log_trace(logger, "Bitmap mapeado a memoria (ptr=%p, bytes=%zu)", g_bitmap_ptr, g_bitmap_bytes);
    }
    

    return 0;
}
