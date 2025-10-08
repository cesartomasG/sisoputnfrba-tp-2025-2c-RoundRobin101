#include "storage_init.h"
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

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
        // No se crea ni borra nada, solo se usan los valores del superblock
    }

    return 0;
}
