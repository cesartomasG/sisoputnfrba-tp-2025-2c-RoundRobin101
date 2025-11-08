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
#include <sys/mman.h>

// ============================================================
// Globals del bitmap (simple cache en proceso Storage)
// ============================================================
static void*  g_bitmap_ptr   = NULL;     // puntero mmapeado
static size_t g_bitmap_bytes = 0;        // tamaño en bytes

void* storage_bitmap_ptr(void) { return g_bitmap_ptr; }
size_t storage_bitmap_bytes(void) { return g_bitmap_bytes; }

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
        fprintf(stderr, "Lectura incompleta del bloque (esperaba %zu, leí %zd)\n", block_size, leidos);
        free(buffer);
        return NULL;
    }

    char* md5_hex = crypto_md5(buffer, block_size);
    free(buffer);

    return md5_hex; // el caller hace free()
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
    char ruta[PATH_MAX];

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
        char block_path[PATH_MAX];
        snprintf(block_path, sizeof(block_path), "%s/block%04d.dat", ruta, i);
        int fd = open(block_path, O_CREAT | O_RDWR | O_TRUNC, 0666);
        if (fd == -1) {
            log_error(logger, "Error creando bloque '%s': %s", block_path, strerror(errno));
            return -1;
        }
        ftruncate(fd, block_size);
        close(fd);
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
    char ruta_initial[PATH_MAX], ruta_base[PATH_MAX], ruta_logical[PATH_MAX];
    snprintf(ruta_initial, sizeof(ruta_initial), "%s/%s/%s", base_path, DIR_FILES, "initial_file");
    snprintf(ruta_base, sizeof(ruta_base), "%s/%s", ruta_initial, "BASE");
    snprintf(ruta_logical, sizeof(ruta_logical), "%s/%s", ruta_base, "logical_blocks");
    mkdir(ruta_initial, 0777);
    mkdir(ruta_base, 0777);
    mkdir(ruta_logical, 0777);
    log_trace(logger, "Estructura lógica creada para initial_file:BASE");

    // 4. Crear hard link bloque físico -> bloque lógico
    char ruta_logico0[PATH_MAX];
    snprintf(ruta_logico0, sizeof(ruta_logico0), "%s/000000.dat", ruta_logical);
    if (link(ruta_bloque0, ruta_logico0) == -1) {
        log_error(logger, "Error creando hard link: %s", strerror(errno));
        return -1;
    }
    log_trace(logger, "Hard link creado: %s -> %s", ruta_logico0, ruta_bloque0);

    // 5. Crear metadata.config
    char ruta_metadata[PATH_MAX];
    snprintf(ruta_metadata, sizeof(ruta_metadata), "%s/metadata.config", ruta_base);
    FILE* metadata = fopen(ruta_metadata, "w");
    if (metadata) {
        fprintf(metadata, "BLOQUES=[0]\n");
        fprintf(metadata, "TAMANIO=%d\n", block_size);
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
        if (hash) {
            fprintf(hash, "0=%s\n", md5_hex);
            fclose(hash);
            log_trace(logger, "Hash index actualizado para bloque 0: %s", md5_hex);
        } else {
            log_error(logger, "Error abriendo %s para escribir hash: %s", ruta, strerror(errno));
        }
        free(md5_hex); // liberar memoria
    }
    return 0;
}

// ------------------------------------------------------------
// Lee block_size y total_blocks desde el superblock.config.
// ------------------------------------------------------------
static int leer_superblock(const char* base_path, int* block_size, int* total_blocks, t_log* logger) {
    char ruta[PATH_MAX];
    snprintf(ruta, sizeof(ruta), "%s/%s", base_path, SUPERBLOCK_FILE);

    t_config* sb = config_create(ruta);
    if (!sb) {
        log_error(logger, "No se pudo abrir '%s'", ruta);
        return -1;
    }

    *block_size = config_get_int_value(sb, "BLOCK_SIZE");
    int fs_size = config_get_int_value(sb, "FS_SIZE");
    *total_blocks = fs_size / (*block_size);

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
