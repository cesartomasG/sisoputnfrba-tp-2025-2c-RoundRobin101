#ifndef STORAGE_FUNCTIONS_H_
#define STORAGE_FUNCTIONS_H_

#include <commons/log.h>
#include <commons/config.h>
#include <limits.h>
#include <stddef.h>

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

// Acceso al bitmap mapeado en memoria (FRESH START=FALSE))
void*  storage_bitmap_ptr(void);
size_t storage_bitmap_bytes(void);

#endif /* STORAGE_FUNCTIONS_H_ */
