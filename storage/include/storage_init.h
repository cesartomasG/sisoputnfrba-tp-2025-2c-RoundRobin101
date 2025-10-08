#ifndef STORAGE_INIT_H_
#define STORAGE_INIT_H_

#include <commons/log.h>
#include <commons/config.h>
#include <limits.h>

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

#endif /* STORAGE_INIT_H_ */
