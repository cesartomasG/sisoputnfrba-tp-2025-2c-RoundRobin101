#include "storage_operations.h"
#include "storage_functions.h"
#include <sys/stat.h>
#include <string.h>
#include <stdlib.h>
#include <limits.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <dirent.h>
#include <stdbool.h>

t_handler_func storage_handlers[] = {
    [CREATE]   = storage_handle_create,
    [TRUNCATE] = storage_handle_truncate,
    [WRITE]    = storage_handle_write,
    [READ]     = storage_handle_read,
    [TAG]      = storage_handle_tag,
    [COMMIT]   = storage_handle_commit,
    [FLUSH]    = storage_handle_flush,
    [DELETE]   = storage_handle_delete,
    [END]      = storage_handle_end
};


static int eliminar_directorio_recursivo(const char* path, t_log* logger) {
    DIR* dir = opendir(path);
    if (!dir) {
        if (errno == ENOENT) {
            return 0; // No existe, considerar éxito
        }
        log_error(logger, "No se pudo abrir directorio '%s': %s", path, strerror(errno));
        return -1;
    }
    
    struct dirent* entry;
    char ruta_completa[PATH_MAX];
    int resultado = 0;
    
    while ((entry = readdir(dir)) != NULL) {
        // Saltar . y ..
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        
        snprintf(ruta_completa, sizeof(ruta_completa), "%s/%s", path, entry->d_name);
        
        struct stat st;
        if (stat(ruta_completa, &st) == -1) {
            log_warning(logger, "No se pudo obtener stat de '%s': %s", ruta_completa, strerror(errno));
            continue;
        }
        
        if (S_ISDIR(st.st_mode)) {
            // Es un directorio, recursión
            if (eliminar_directorio_recursivo(ruta_completa, logger) == -1) {
                resultado = -1;
            }
        } else {
            // Es un archivo, eliminar
            if (unlink(ruta_completa) == -1) {
                log_warning(logger, "No se pudo eliminar archivo '%s': %s", ruta_completa, strerror(errno));
                resultado = -1;
            }
        }
    }
    
    closedir(dir);
    
    // Finalmente, eliminar el directorio vacío
    if (rmdir(path) == -1) {
        log_warning(logger, "No se pudo eliminar directorio '%s': %s", path, strerror(errno));
        resultado = -1;
    }
    
    return resultado;
}

int storage_handle_create(t_log* logger, int socket_cliente, t_paquete* paquete) {
    storage_lock_fs();
    
    // Deserializar: query_id, tipo (ya viene en op_code), file, tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - CREATE: %s:%s", query_id, file, tag);
    
    // Crear estructura de directorios: files/<file>/<tag>/logical_blocks/
    char ruta_file[PATH_MAX], ruta_tag[PATH_MAX], ruta_logical[PATH_MAX];
    snprintf(ruta_file, sizeof(ruta_file), "%s/%s/%s", punto_montaje_global, DIR_FILES, file);
    snprintf(ruta_tag, sizeof(ruta_tag), "%s/%s", ruta_file, tag);
    snprintf(ruta_logical, sizeof(ruta_logical), "%s/logical_blocks", ruta_tag);
    
    mkdir(ruta_file, 0777);
    mkdir(ruta_tag, 0777);
    mkdir(ruta_logical, 0777);
    
    // Crear metadata.config inicial vacío
    t_metadata meta;
    meta.bloques = NULL;
    meta.cantidad_bloques = 0;
    meta.tamanio = 0;
    
    if (metadata_escribir(punto_montaje_global, file, tag, &meta, logger) == -1) {
        log_error(logger, "## Query %u - Error escribiendo metadata para %s:%s", query_id, file, tag);
        storage_unlock_fs();
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }
    
    log_info(logger, "##%u - File Creado %s:%s", query_id, file, tag);
    
    storage_unlock_fs();
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    return 0;
}

int storage_handle_truncate(t_log* logger, int socket_cliente, t_paquete* paquete) {
    storage_lock_fs();
    
    // Deserializar: query_id, tipo, file, tag, tamanio_nuevo
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    uint32_t tamanio_nuevo = buffer_read_uint32(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - TRUNCATE: %s:%s tamaño_nuevo=%u", 
             query_id, file, tag, tamanio_nuevo);
    
    // Leer metadata actual
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta) {
        log_error(logger, "## Query %u - No se pudo leer metadata de %s:%s", query_id, file, tag);
        storage_unlock_fs();
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }
    
    // Calcular cantidad de bloques necesarios
    int bloques_necesarios = (tamanio_nuevo + block_size - 1) / block_size;
    int bloques_actuales = meta->cantidad_bloques;
    
    if (bloques_necesarios > bloques_actuales) {
        // Necesitamos expandir: asignar nuevos bloques
        int* nuevos_bloques = calloc(bloques_necesarios, sizeof(int));
        if (meta->bloques) {
            memcpy(nuevos_bloques, meta->bloques, bloques_actuales * sizeof(int));
            free(meta->bloques);
        }
        
        storage_lock_bitmap();
        for (int i = bloques_actuales; i < bloques_necesarios; i++) {
            int bloque_nuevo = bitmap_find_first_free();
            if (bloque_nuevo == -1) {
                log_error(logger, "## Query %u - No hay bloques libres para expansión", query_id);
                storage_unlock_bitmap();
                storage_unlock_fs();
                metadata_destruir(meta);
                free(nuevos_bloques);
                enviar_tipo_cliente(logger, socket_cliente, INVALID);
                free(file);
                free(tag);
                return -1;
            }
            bitmap_set_bit(bloque_nuevo);
            nuevos_bloques[i] = bloque_nuevo;
            
            // Inicializar el nuevo bloque en ceros
            char ruta_bloque[PATH_MAX];
            snprintf(ruta_bloque, sizeof(ruta_bloque), 
                     "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_nuevo);
            int fd = open(ruta_bloque, O_WRONLY);
            if (fd != -1) {
                char* zeros = calloc(block_size, 1);
                write(fd, zeros, block_size);
                free(zeros);
                close(fd);
            }
            
            // Crear hardlink
            char ruta_logical[PATH_MAX], ruta_logico[PATH_MAX];
            snprintf(ruta_logical, sizeof(ruta_logical), "%s/%s/%s/%s/logical_blocks", 
                     punto_montaje_global, DIR_FILES, file, tag);
            snprintf(ruta_logico, sizeof(ruta_logico), "%s/%06d.dat", ruta_logical, i);
            link(ruta_bloque, ruta_logico);
            
            log_info(logger, "##%u - Bloque Físico Reservado - Número de Bloque: %d", 
                      query_id, bloque_nuevo);
        }
        storage_unlock_bitmap();
        
        meta->bloques = nuevos_bloques;
        meta->cantidad_bloques = bloques_necesarios;
        
    } else if (bloques_necesarios < bloques_actuales) {
        // Necesitamos reducir: liberar bloques sobrantes
        storage_lock_bitmap();
        for (int i = bloques_necesarios; i < bloques_actuales; i++) {
            if (meta->bloques[i] != -1) {
                bitmap_clear_bit(meta->bloques[i]);
                log_info(logger, "##%u - Bloque Físico Liberado - Número de Bloque: %d", 
                          query_id, meta->bloques[i]);
            }
        }
        storage_unlock_bitmap();
        
        // Reducir el array
        if (bloques_necesarios > 0) {
            int* nuevos_bloques = malloc(bloques_necesarios * sizeof(int));
            memcpy(nuevos_bloques, meta->bloques, bloques_necesarios * sizeof(int));
            free(meta->bloques);
            meta->bloques = nuevos_bloques;
        } else {
            free(meta->bloques);
            meta->bloques = NULL;
        }
        meta->cantidad_bloques = bloques_necesarios;
    }
    
    // Actualizar tamaño
    meta->tamanio = tamanio_nuevo;
    
    // Guardar metadata actualizada
    metadata_escribir(punto_montaje_global, file, tag, meta, logger);
    
    log_info(logger, "##%u - File Truncado %s:%s - Tamaño: %u", 
             query_id, file, tag, tamanio_nuevo);
    
    storage_unlock_fs();
    metadata_destruir(meta);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    return 0;
}


int storage_handle_write(t_log* logger, int socket_cliente, t_paquete* paquete) {
    storage_lock_fs();
    
    // Deserializar: query_id, tipo, file, tag, direccion_base, contenido
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    uint32_t direccion_base = buffer_read_uint32(paquete->buffer, &offset); // número de bloque lógico
    
    // Leer el tamaño del contenido y luego los datos binarios
    uint32_t tamanio_contenido = buffer_read_uint32(paquete->buffer, &offset);
    void* contenido = malloc(tamanio_contenido);
    if (!contenido) {
        log_error(logger, "## Query %u - Error allocating memory for WRITE content", query_id);
        storage_unlock_fs();
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }
    // Copiar datos binarios directamente del stream del buffer
    memcpy(contenido, (char*)paquete->buffer->stream + offset, tamanio_contenido);
    offset += tamanio_contenido;
    
    log_info(logger, "## Query %u - WRITE: %s:%s bloque=%u tamaño=%u", 
             query_id, file, tag, direccion_base, tamanio_contenido);
    
    // Leer metadata actual
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta) {
        log_error(logger, "## Query %u - No se pudo leer metadata de %s:%s", query_id, file, tag);
        storage_unlock_fs();
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        free(contenido);
        return -1;
    }
    
    // Calcular MD5 del contenido para deduplicación
    storage_lock_hash();
    char* md5_contenido = calcular_md5_contenido(contenido, tamanio_contenido);
    int bloque_existente = -1;
    if (md5_contenido) {
        bloque_existente = buscar_bloque_por_md5(punto_montaje_global, md5_contenido, logger);
    }
    storage_unlock_hash();
    
    // Verificar si el bloque lógico ya existe o necesitamos crear/reusar uno
    int bloque_fisico = -1;
    int bloque_fisico_anterior = -1;
    
    if (direccion_base < meta->cantidad_bloques && meta->bloques[direccion_base] != -1) {
        // Ya existe un bloque asignado
        bloque_fisico_anterior = meta->bloques[direccion_base];
        
        // Si encontramos deduplicación y es diferente al actual, reasignar
        if (bloque_existente != -1 && bloque_existente != bloque_fisico_anterior) {
            bloque_fisico = bloque_existente;
            
            // Liberar el bloque anterior si no es compartido por otros bloques lógicos
            bool bloque_anterior_usado = false;
            for (int i = 0; i < meta->cantidad_bloques; i++) {
                if (i != direccion_base && meta->bloques[i] == bloque_fisico_anterior) {
                    bloque_anterior_usado = true;
                    break;
                }
            }
            if (!bloque_anterior_usado) {
                storage_lock_bitmap();
                bitmap_clear_bit(bloque_fisico_anterior);
                storage_unlock_bitmap();
                log_info(logger, "##%u - Bloque Físico Liberado - Número de Bloque: %d", 
                         query_id, bloque_fisico_anterior);
            }
            
            meta->bloques[direccion_base] = bloque_fisico;
            
            log_info(logger, "##%u - %s:%s Bloque Lógico %u se reasigna de %d a %d", 
                     query_id, file, tag, direccion_base, bloque_fisico_anterior, bloque_fisico);
        } else {
            // Usar el bloque físico actual
            bloque_fisico = bloque_fisico_anterior;
        }
    } else {
        // No existe bloque asignado, necesitamos asignar uno
        if (bloque_existente != -1) {
            // Reusar bloque existente con mismo MD5 (deduplicación)
            bloque_fisico = bloque_existente;
            log_trace(logger, "## Query %u - Reusando bloque físico %d por deduplicación MD5", 
                      query_id, bloque_fisico);
        } else {
            // Asignar un nuevo bloque físico
            storage_lock_bitmap();
            bloque_fisico = bitmap_find_first_free();
            if (bloque_fisico == -1) {
                log_error(logger, "## Query %u - No hay bloques libres disponibles", query_id);
                storage_unlock_bitmap();
                storage_unlock_fs();
                metadata_destruir(meta);
                enviar_tipo_cliente(logger, socket_cliente, INVALID);
                free(file);
                free(tag);
                free(contenido);
                if (md5_contenido) free(md5_contenido);
                return -1;
            }
            bitmap_set_bit(bloque_fisico);
            storage_unlock_bitmap();
            
            log_info(logger, "##%u - Bloque Físico Reservado - Número de Bloque: %d", 
                      query_id, bloque_fisico);
        }
        
        // Expandir el array de bloques en metadata si es necesario
        if (direccion_base >= meta->cantidad_bloques) {
            int nuevo_tam = direccion_base + 1;
            int* nuevos_bloques = calloc(nuevo_tam, sizeof(int));
            if (meta->bloques) {
                memcpy(nuevos_bloques, meta->bloques, meta->cantidad_bloques * sizeof(int));
                free(meta->bloques);
            }
            // Llenar los huecos intermedios con -1 (sin asignar)
            for (int i = meta->cantidad_bloques; i < nuevo_tam; i++) {
                nuevos_bloques[i] = -1;
            }
            meta->bloques = nuevos_bloques;
            meta->cantidad_bloques = nuevo_tam;
        }
        
        meta->bloques[direccion_base] = bloque_fisico;
    }
    
    // Escribir contenido en el bloque físico (solo si no estamos reusando por deduplicación)
    char ruta_bloque_fisico[PATH_MAX];
    snprintf(ruta_bloque_fisico, sizeof(ruta_bloque_fisico), 
             "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_fisico);
    
    // Solo escribir si es un bloque nuevo (no deduplicado)
    if (bloque_existente == -1 || bloque_existente != bloque_fisico) {
        int fd = open(ruta_bloque_fisico, O_WRONLY);
        if (fd == -1) {
            log_error(logger, "## Query %u - Error abriendo bloque físico %d: %s", 
                      query_id, bloque_fisico, strerror(errno));
            storage_unlock_fs();
            metadata_destruir(meta);
            enviar_tipo_cliente(logger, socket_cliente, INVALID);
            free(file);
            free(tag);
            free(contenido);
            if (md5_contenido) free(md5_contenido);
            return -1;
        }
        
        // Aplicar retardo de operación de escritura
        usleep(retardo_operacion_global);
        
        // Aplicar retardo de acceso a bloque
        usleep(retardo_acceso_bloque_global);
        
        // Escribir hasta block_size bytes (truncar si es necesario)
        size_t bytes_a_escribir = (tamanio_contenido > block_size) ? block_size : tamanio_contenido;
        write(fd, contenido, bytes_a_escribir);
        close(fd);
    }
    
    // Crear/actualizar hardlink lógico
    char ruta_logical[PATH_MAX], ruta_logico[PATH_MAX];
    snprintf(ruta_logical, sizeof(ruta_logical), "%s/%s/%s/%s/logical_blocks", 
             punto_montaje_global, DIR_FILES, file, tag);
    snprintf(ruta_logico, sizeof(ruta_logico), "%s/%06u.dat", ruta_logical, direccion_base);
    
    // Si ya existe el link, eliminarlo primero
    unlink(ruta_logico);
    if (link(ruta_bloque_fisico, ruta_logico) == -1) {
        log_warning(logger, "## Query %u - No se pudo crear hardlink lógico: %s", query_id, strerror(errno));
    } else {
        log_info(logger, "##%u - %s:%s Se agregó el hard link del bloque lógico %u al bloque físico %d", 
                 query_id, file, tag, direccion_base, bloque_fisico);
    }
    
    // Actualizar tamaño en metadata (si crece)
    int nuevo_tamanio = (direccion_base + 1) * block_size;
    if (nuevo_tamanio > meta->tamanio) {
        meta->tamanio = nuevo_tamanio;
    }
    
    // Guardar metadata actualizada
    metadata_escribir(punto_montaje_global, file, tag, meta, logger);
    
    // Registrar MD5 en hash index solo si es un bloque nuevo (no deduplicado)
    if (bloque_existente == -1) {
        storage_lock_hash();
        if (md5_contenido) {
            char ruta_hash[PATH_MAX];
            snprintf(ruta_hash, sizeof(ruta_hash), "%s/%s", punto_montaje_global, HASH_INDEX_FILE);
            FILE* hash_file = fopen(ruta_hash, "a");
            if (hash_file) {
                fprintf(hash_file, "%d=%s\n", bloque_fisico, md5_contenido);
                fclose(hash_file);
            }
        }
        storage_unlock_hash();
    }
    
    if (md5_contenido) free(md5_contenido);
    
    log_info(logger, "##%u - Bloque Lógico Escrito %s:%s - Número de Bloque: %u", 
             query_id, file, tag, direccion_base);
    
    storage_unlock_fs();
    metadata_destruir(meta);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    free(contenido);
    return 0;
}

int storage_handle_read(t_log* logger, int socket_cliente, t_paquete* paquete) {
    storage_lock_fs();
    
    // Deserializar: query_id, tipo, file, tag, direccion_base, tamanio
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    uint32_t direccion_base = buffer_read_uint32(paquete->buffer, &offset); // bloque lógico
    uint32_t tamanio = buffer_read_uint32(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - READ: %s:%s bloque=%u tamaño=%u", 
             query_id, file, tag, direccion_base, tamanio);
    
    // Leer metadata
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta || direccion_base >= meta->cantidad_bloques) {
        log_error(logger, "## Query %u - Bloque lógico %u fuera de rango para %s:%s", 
                  query_id, direccion_base, file, tag);
        storage_unlock_fs();
        if (meta) metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }
    
    int bloque_fisico = meta->bloques[direccion_base];
    
    // Leer contenido del bloque físico
    char ruta_bloque[PATH_MAX];
    snprintf(ruta_bloque, sizeof(ruta_bloque), 
             "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_fisico);
    
    int fd = open(ruta_bloque, O_RDONLY);
    if (fd == -1) {
        log_error(logger, "## Query %u - Error abriendo bloque físico %d: %s", 
                  query_id, bloque_fisico, strerror(errno));
        storage_unlock_fs();
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }
    
    // Aplicar retardo de operación de lectura
    usleep(retardo_operacion_global);
    
    // Aplicar retardo de acceso a bloque
    usleep(retardo_acceso_bloque_global);
    
    // Leer hasta block_size o tamanio solicitado
    size_t bytes_a_leer = (tamanio > block_size) ? block_size : tamanio;
    void* contenido = malloc(bytes_a_leer);
    ssize_t leidos = read(fd, contenido, bytes_a_leer);
    close(fd);
    
    if (leidos != bytes_a_leer) {
        log_error(logger, "## Query %u - Lectura incompleta del bloque", query_id);
        storage_unlock_fs();
        metadata_destruir(meta);
        free(contenido);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }
    
    // Construir y enviar READ_RESPONSE al Worker
    // Formato: query_id, file, tag, tamanio, contenido
    int buffer_size = sizeof(uint32_t) + 
                      sizeof(uint32_t) + strlen(file) + 1 +
                      sizeof(uint32_t) + strlen(tag) + 1 +
                      sizeof(uint32_t) + bytes_a_leer;
    
    t_buffer* resp_buffer = buffer_create(buffer_size);
    int resp_offset = 0;
    buffer_add_uint32(resp_buffer, &resp_offset, query_id);
    buffer_add_string(resp_buffer, &resp_offset, file);
    buffer_add_string(resp_buffer, &resp_offset, tag);
    buffer_add_uint32(resp_buffer, &resp_offset, bytes_a_leer);
    
    // Agregar contenido binario
    resp_buffer->stream = realloc(resp_buffer->stream, resp_offset + bytes_a_leer);
    memcpy(resp_buffer->stream + resp_offset, contenido, bytes_a_leer);
    resp_offset += bytes_a_leer;
    resp_buffer->size = resp_offset;
    
    t_paquete* resp_paquete = crear_paquete(READ_RESPONSE, resp_buffer);
    enviar_paquete(logger, resp_paquete, socket_cliente);
    eliminar_paquete(resp_paquete);
    
    log_info(logger, "##%u - Bloque Lógico Leído %s:%s - Número de Bloque: %u", 
             query_id, file, tag, direccion_base);
    
    storage_unlock_fs();
    metadata_destruir(meta);
    free(contenido);
    free(file);
    free(tag);
    return 0;
}

int storage_handle_tag(t_log* logger, int socket_cliente, t_paquete* paquete) {
    storage_lock_fs();
    
    // Deserializar: query_id, tipo, file_origen, tag_origen, file_destino, tag_destino
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file_origen = buffer_read_string(paquete->buffer, &offset);
    char* tag_origen = buffer_read_string(paquete->buffer, &offset);
    char* file_destino = buffer_read_string(paquete->buffer, &offset);
    char* tag_destino = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - TAG: %s:%s -> %s:%s", 
             query_id, file_origen, tag_origen, file_destino, tag_destino);
    
    // Leer metadata del origen
    t_metadata* meta_origen = metadata_leer(punto_montaje_global, file_origen, tag_origen, logger);
    if (!meta_origen) {
        log_error(logger, "## Query %u - No se pudo leer metadata de origen %s:%s", 
                  query_id, file_origen, tag_origen);
        storage_unlock_fs();
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file_origen);
        free(tag_origen);
        free(file_destino);
        free(tag_destino);
        return -1;
    }
    
    // Crear estructura de directorios destino
    char ruta_file_dest[PATH_MAX], ruta_tag_dest[PATH_MAX], ruta_logical_dest[PATH_MAX];
    snprintf(ruta_file_dest, sizeof(ruta_file_dest), "%s/%s/%s", 
             punto_montaje_global, DIR_FILES, file_destino);
    snprintf(ruta_tag_dest, sizeof(ruta_tag_dest), "%s/%s", ruta_file_dest, tag_destino);
    snprintf(ruta_logical_dest, sizeof(ruta_logical_dest), "%s/logical_blocks", ruta_tag_dest);
    
    mkdir(ruta_file_dest, 0777);
    mkdir(ruta_tag_dest, 0777);
    mkdir(ruta_logical_dest, 0777);
    
    // Copiar metadata (mismos bloques físicos, mismo tamaño)
    t_metadata meta_destino;
    meta_destino.cantidad_bloques = meta_origen->cantidad_bloques;
    meta_destino.tamanio = meta_origen->tamanio;
    if (meta_origen->cantidad_bloques > 0) {
        meta_destino.bloques = malloc(sizeof(int) * meta_origen->cantidad_bloques);
        memcpy(meta_destino.bloques, meta_origen->bloques, sizeof(int) * meta_origen->cantidad_bloques);
    } else {
        meta_destino.bloques = NULL;
    }
    
    // Crear hardlinks a los mismos bloques físicos
    for (int i = 0; i < meta_origen->cantidad_bloques; i++) {
        int bloque_fisico = meta_origen->bloques[i];
        if (bloque_fisico == -1) continue;
        
        char ruta_bloque_fisico[PATH_MAX], ruta_logico_dest[PATH_MAX];
        snprintf(ruta_bloque_fisico, sizeof(ruta_bloque_fisico), 
                 "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_fisico);
        snprintf(ruta_logico_dest, sizeof(ruta_logico_dest), 
                 "%s/%06d.dat", ruta_logical_dest, i);
        
        if (link(ruta_bloque_fisico, ruta_logico_dest) == -1) {
            log_warning(logger, "## Query %u - No se pudo crear hardlink para bloque %d: %s", 
                        query_id, i, strerror(errno));
        } else {
            log_info(logger, "##%u - %s:%s Se agregó el hard link del bloque lógico %d al bloque físico %d", 
                     query_id, file_destino, tag_destino, i, bloque_fisico);
        }
    }
    
    // Guardar metadata destino
    metadata_escribir(punto_montaje_global, file_destino, tag_destino, &meta_destino, logger);
    
    log_info(logger, "##%u - Tag creado %s:%s", 
             query_id, file_destino, tag_destino);
    
    storage_unlock_fs();
    metadata_destruir(meta_origen);
    if (meta_destino.bloques) free(meta_destino.bloques);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file_origen);
    free(tag_origen);
    free(file_destino);
    free(tag_destino);
    return 0;
}

int storage_handle_commit(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // COMMIT en Storage no hace nada especial, el Worker ya hizo FLUSH previo
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "##%u - Commit de File:Tag %s:%s", query_id, file, tag);
    
    free(file);
    free(tag);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_flush(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // FLUSH se maneja con múltiples WRITEs desde Worker
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "##%u - Commit de File:Tag %s:%s", query_id, file, tag);
    
    free(file);
    free(tag);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_delete(t_log* logger, int socket_cliente, t_paquete* paquete) {
    storage_lock_fs();
    
    // Deserializar: query_id, tipo, file, tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    buffer_read_uint32(paquete->buffer, &offset); // tipo_op (no usado)
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - DELETE: %s:%s", query_id, file, tag);
    
    // Leer metadata para obtener bloques a liberar
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (meta) {
        // Liberar bloques en el bitmap
        storage_lock_bitmap();
        for (int i = 0; i < meta->cantidad_bloques; i++) {
            log_info(logger, "##%u - %s:%s Se eliminó el hard link del bloque lógico %d al bloque físico %d", 
                     query_id, file, tag, i, meta->bloques[i]);
            log_info(logger, "##%u - Bloque Físico Liberado - Número de Bloque: %d", 
                     query_id, meta->bloques[i]);
            bitmap_clear_bit(meta->bloques[i]);
        }
        storage_unlock_bitmap();
        
        metadata_destruir(meta);
    }
    
    // Eliminar estructura de directorios
    char ruta_tag[PATH_MAX];
    snprintf(ruta_tag, sizeof(ruta_tag), "%s/%s/%s/%s", punto_montaje_global, DIR_FILES, file, tag);
    
    // Eliminar archivos y directorios recursivamente
    log_debug(logger, "## Query %u - Eliminando directorio: %s", query_id, ruta_tag);
    if (eliminar_directorio_recursivo(ruta_tag, logger) == -1) {
        log_warning(logger, "## Query %u - No se pudo eliminar completamente '%s', pero continuamos", query_id, ruta_tag);
    }
    
    log_info(logger, "##%u - Tag Eliminado %s:%s", query_id, file, tag);
    
    storage_unlock_fs();
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    return 0;
}

int storage_handle_end(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // END no requiere acción en Storage
    log_info(logger, "## END recibido");
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}
