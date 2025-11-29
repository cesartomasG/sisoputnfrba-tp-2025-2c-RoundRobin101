#define _GNU_SOURCE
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
#include <commons/string.h>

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
    // Deserializar PRIMERO para conocer file:tag antes de lockear
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - CREATE: %s:%s", query_id, file, tag);
    
    // Validar nombres de file y tag (antes de lockear)
    if (!validar_nombre(file, logger) || !validar_nombre(tag, logger)) {
        log_error(logger, "## Query %u - CREATE rechazado: nombre inválido", query_id);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag);
        return -1;
    }
    
    // Adquirir lock granular para este File:Tag específico
    pthread_mutex_t* lock = storage_acquire_file_tag_lock(file, tag);
    
    // Aplicar retardo de operación global según consigna
    usleep(retardo_operacion_global);
    
    // Comprobar existencia previa: no sobrescribir
    char ruta_dest[PATH_MAX];
    snprintf(ruta_dest, sizeof(ruta_dest), "%s/%s/%s/%s", punto_montaje_global, DIR_FILES, file, tag);
    struct stat sttmp;
    if (stat(ruta_dest, &sttmp) == 0) {
        log_warning(logger, "## Query %u - CREATE falla: destino ya existe %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag);
        return -1;
    }

    // Crear estructura de directorios: files/<file>/<tag>/logical_blocks/
    char *ruta_file=NULL, *ruta_tag=NULL, *ruta_logical=NULL;
    if (asprintf(&ruta_file, "%s/%s/%s", punto_montaje_global, DIR_FILES, file) < 0) ruta_file=NULL;
    if (ruta_file && asprintf(&ruta_tag, "%s/%s", ruta_file, tag) < 0) ruta_tag=NULL;
    if (ruta_tag && asprintf(&ruta_logical, "%s/logical_blocks", ruta_tag) < 0) ruta_logical=NULL;
    if (!ruta_file || !ruta_tag || !ruta_logical) {
        log_error(logger, "## Query %u - Falla alloc rutas CREATE", query_id);
        free(ruta_file); free(ruta_tag); free(ruta_logical);
        storage_release_file_tag_lock(file, tag, lock);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag);
        return -1;
    }
    mkdir(ruta_file, 0777);
    mkdir(ruta_tag, 0777);
    mkdir(ruta_logical, 0777);
    
    // Crear metadata.config inicial vacío
    t_metadata meta;
    meta.bloques = NULL;
    meta.cantidad_bloques = 0;
    meta.tamanio = 0;
    meta.estado = strdup("WORK_IN_PROGRESS");
    
    if (metadata_escribir(punto_montaje_global, file, tag, &meta, logger) == -1) {
        log_error(logger, "## Query %u - Error escribiendo metadata para %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        free(meta.estado);
        free(ruta_file); free(ruta_tag); free(ruta_logical);
        return -1;
    }
    
    log_info(logger, "##%u - File Creado %s:%s", query_id, file, tag);
    
    // Liberar lock granular
    storage_release_file_tag_lock(file, tag, lock);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    free(meta.estado);
    free(ruta_file); free(ruta_tag); free(ruta_logical);
    return 0;
}

int storage_handle_truncate(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // Deserializar PRIMERO para conocer file:tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    uint32_t tamanio_nuevo = buffer_read_uint32(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - TRUNCATE: %s:%s tamaño_nuevo=%u", 
             query_id, file, tag, tamanio_nuevo);
    
    // Adquirir lock granular para este File:Tag
    pthread_mutex_t* lock = storage_acquire_file_tag_lock(file, tag);
    
    usleep(retardo_operacion_global);
    
    // Leer metadata actual
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta) {
        log_error(logger, "## Query %u - No se pudo leer metadata de %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }
    
    // Rechazar si ya fue COMMITED (no se debe truncar)
    if (meta->estado && strcmp(meta->estado, "COMMITED") == 0) {
        log_error(logger, "## Query %u - TRUNCATE rechazado, estado=COMMITED %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag);
        return -1;
    }

    // Calcular cantidad de bloques necesarios
    int bloques_necesarios = (tamanio_nuevo + block_size - 1) / block_size;
    int bloques_actuales = meta->cantidad_bloques;
    
    if (bloques_necesarios > bloques_actuales) {
        // Expansión reutilizando bloque físico 0 para bloques nuevos (dedupe de ceros)
        int* nuevos = calloc(bloques_necesarios, sizeof(int));
        if (!nuevos) {
            log_error(logger, "## Query %u - Error alocando memoria para la expansión de bloques", query_id);
            metadata_destruir(meta);
            enviar_tipo_cliente(logger, socket_cliente, INVALID);
            free(file); free(tag);
            return -1;
        }
        if (meta->bloques) memcpy(nuevos, meta->bloques, bloques_actuales * sizeof(int));

        free(meta->bloques); 
        meta->bloques = nuevos;
        for (int i=bloques_actuales;i<bloques_necesarios;i++) {
            meta->bloques[i] = 0; // mapear al bloque físico 0
            char ruta_logico[PATH_MAX];
            ruta_bloque_logico(ruta_logico, sizeof(ruta_logico), punto_montaje_global, file, tag, i);
            unlink(ruta_logico); // por si existía
            char ruta_fisico[PATH_MAX];
            ruta_bloque_fisico(ruta_fisico, sizeof(ruta_fisico), punto_montaje_global, 0);
            if (link(ruta_fisico, ruta_logico)==-1) {
                log_warning(logger, "##%u - No se pudo crear hard link expansion bloque %d: %s", query_id, i, strerror(errno));
            } else {
                log_info(logger, "##%u - %s:%s Hard link expansión bloque lógico %d -> físico 0", query_id, file, tag, i);
            }
        }
        meta->cantidad_bloques = bloques_necesarios;
    } else if (bloques_necesarios < bloques_actuales) {
        // Reducción segura: unlink lógico y liberar físico solo si última referencia
        for (int i=bloques_necesarios;i<bloques_actuales;i++) {
            int bf = meta->bloques[i];
            if (bf == -1) continue;
            char ruta_logico[PATH_MAX];
            ruta_bloque_logico(ruta_logico, sizeof(ruta_logico), punto_montaje_global, file, tag, i);
            unlink(ruta_logico);
            log_info(logger, "##%u - %s:%s Se eliminó hard link reducción bloque lógico %d -> físico %d", query_id, file, tag, i, bf);
            int nlink = physical_block_nlink(punto_montaje_global, bf, logger);
            if (nlink == 1) { // solo queda el archivo físico
                storage_lock_bitmap();
                bitmap_clear_bit(bf);
                storage_unlock_bitmap();
                storage_lock_hash();
                hash_index_remove(punto_montaje_global, bf, logger);
                storage_unlock_hash();
                log_info(logger, "##%u - Bloque Físico Liberado - Número de Bloque: %d", query_id, bf);
            }
        }
        // Reducir array
        if (bloques_necesarios == 0) {
            free(meta->bloques); meta->bloques=NULL; meta->cantidad_bloques=0;
        } else {
            int* nuevo = malloc(sizeof(int)*bloques_necesarios);
            memcpy(nuevo, meta->bloques, sizeof(int)*bloques_necesarios);
            free(meta->bloques); meta->bloques = nuevo; meta->cantidad_bloques = bloques_necesarios;
        }
    }
    
    // Actualizar tamaño
    meta->tamanio = tamanio_nuevo;
    
    // Guardar metadata actualizada
    metadata_escribir(punto_montaje_global, file, tag, meta, logger);
    
    log_info(logger, "##%u - File Truncado %s:%s - Tamaño: %u", 
             query_id, file, tag, tamanio_nuevo);
    
    // Liberar lock granular
    storage_release_file_tag_lock(file, tag, lock);
    metadata_destruir(meta);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    return 0;
}

int storage_handle_write(t_log* logger, int socket_cliente, t_paquete* paquete){

    if (!paquete || !paquete->buffer || !paquete->buffer->stream) {
        log_error(logger, "## Instrucción WRITE: Paquete inválido recibido");
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        return -1;
    }

    // Deserializar PRIMERO para conocer FILE:TAG
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);

    // Validar que FILE y TAG no sean NULL
    if (!file || !tag) {
        log_error(logger, "## Query %u - WRITE: FILE O TAG NULL después de deserializar", query_id);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        if (file) free(file);
        if (tag) free(tag);
        return -1;
    }

    uint32_t direccion_base = buffer_read_uint32(paquete->buffer, &offset); // número de bloque lógico

    // Leer el tamaño del contenido y luego los datos binarios
    uint32_t tamanio_contenido = buffer_read_uint32(paquete->buffer, &offset);

    // Verificar que tamanio_contenido no exceda block_size
    if (tamanio_contenido > block_size) {
        log_error(logger, "## Query %u - WRITE: tamaño de contenido (%u) excede block_size (%d)", query_id, tamanio_contenido, block_size);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }

    // Verificar que el paquete tenga suficientes bytes
    if (offset + tamanio_contenido > paquete->buffer->size) {
        log_error(logger, "## Query %u - WRITE: paquete malformado. Contenido declarado (%u bytes) excede tamaño del buffer (quedan %d bytes)", query_id, tamanio_contenido, paquete->buffer->size - offset);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }

    void* contenido = malloc(tamanio_contenido);
    if (!contenido) {
        log_error(logger, "## Query %u - Error al asignar memoria para contenido en instrucción WRITE", query_id);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        return -1;
    }

    // Copiar datos binarios directamente del stream del buffer
    memcpy(contenido, (char*)paquete->buffer->stream + offset, tamanio_contenido);
    offset += tamanio_contenido;
    
    log_info(logger, "## Query %u - WRITE: %s:%s bloque=%u tamaño=%u", query_id, file, tag, direccion_base, tamanio_contenido);

    // Adquirir lock granular para este File:Tag
    pthread_mutex_t* lock = storage_acquire_file_tag_lock(file, tag);

    usleep(retardo_operacion_global);

    // Leer metadata actual
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta) {
        log_error(logger, "## Query %u - No se pudo leer metadata de %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        enviar_tipo_cliente(logger, socket_cliente, FILE_NO_ENCONTRADO);
        free(file);
        free(tag);
        free(contenido);
        return -1;
    }

    // Validar estado (no permitir escritura si COMMITED)
    if (meta->estado && strcmp(meta->estado, "COMMITED") == 0) {
        log_error(logger, "## Query %u - WRITE rechazado, estado=COMMITED %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, ESCRITURA_NO_PERMITIDA);
        free(file); 
        free(tag); 
        free(contenido);
        return -1;
    }

    // Verificar que direccion_base esté en rango
    if (direccion_base >= meta->cantidad_bloques) {
        log_error(logger, "## Query %u - WRITE fuera de rango (bloque %u >= cantidad_bloques=%d) %s:%s", query_id, direccion_base, meta->cantidad_bloques, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, LIMITE_EXCEDIDO);
        free(file); 
        free(tag); 
        free(contenido);
        return -1;
    }

    // Ahora SÍ es seguro acceder al array
    int bloque_fisico_anterior = meta->bloques[direccion_base];
    
    // Verificar que el bloque físico anterior sea válido
    if (bloque_fisico_anterior < 0 || bloque_fisico_anterior >= total_blocks) {
        log_error(logger, "## Query %u - Bloque físico anterior inválido: %d (válidos: 0-%d)", query_id, bloque_fisico_anterior, total_blocks - 1);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file); 
        free(tag); 
        free(contenido);
        return -1;
    }

    // Preparar buffer de block_size para MD5 full-block (rellenar con '0' si contenido < block_size)
    void* buffer_block = calloc(block_size, 1);
    if (!buffer_block) {
        log_error(logger, "## Query %u - Error alocando memoria para buffer_block", query_id);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file); 
        free(tag); 
        free(contenido);
        return -1;
    }

    size_t copy_bytes = (tamanio_contenido > (uint32_t)block_size) ? block_size : tamanio_contenido;
    memcpy(buffer_block, contenido, copy_bytes);

    log_trace(logger, "## Query %u - Copiados %zu bytes al buffer_block (tamaño total: %d)", query_id, copy_bytes, block_size);

    // Calcular MD5 full-block
    storage_lock_hash();
    char* md5_full = calcular_md5_buffer_completo(buffer_block, block_size);
    int bloque_existente = (md5_full) ? buscar_bloque_por_md5(punto_montaje_global, md5_full, logger) : -1;
    storage_unlock_hash();
    
    int bloque_fisico = bloque_fisico_anterior;
    bool necesita_escritura = false;
    bool necesita_cow = false;

    // Determinar estrategia de escritura
    if (bloque_existente != -1 && bloque_existente != bloque_fisico_anterior) {
        // CASO 1: Deduplicación - Ya existe otro bloque con el mismo contenido
        bloque_fisico = bloque_existente;
        necesita_escritura = false; // No escribimos, solo re-linkeamos
        log_info(logger, "## Query %u - %s:%s Bloque Lógico %u deduplicado: %d -> %d", query_id, file, tag, direccion_base, bloque_fisico_anterior, bloque_fisico);
    } else {
        // CASO 2: No hay deduplicación posible
        // Verificar si necesitamos COW (Copy-on-Write)
        int nlink_actual = physical_block_nlink(punto_montaje_global, bloque_fisico_anterior, logger);
        
        // COW necesario si:
        // - nlink > 2 (el bloque físico tiene múltiples hard links lógicos)
        // - O si es el bloque 0 y nlink > 1 (el bloque 0 siempre debe preservarse)
        if (nlink_actual > 2 || (bloque_fisico_anterior == 0 && nlink_actual > 1)) {
            necesita_cow = true;
            
            // Reservar nuevo bloque físico
            storage_lock_bitmap();
            int nuevo_bloque = bitmap_find_first_free();
            if (nuevo_bloque == -1) {
                storage_unlock_bitmap();
                log_error(logger, "## Query %u - No hay bloques libres (COW)", query_id);
                storage_release_file_tag_lock(file, tag, lock);
                metadata_destruir(meta);
                enviar_tipo_cliente(logger, socket_cliente, ESPACIO_INSUFICIENTE);
                free(file); 
                free(tag); 
                free(contenido); 
                free(buffer_block); 
                if (md5_full) free(md5_full);
                return -1;
            }
            bitmap_set_bit(nuevo_bloque);
            storage_unlock_bitmap();
            
            bloque_fisico = nuevo_bloque;
            necesita_escritura = true;
            log_info(logger, "##%u - Bloque Físico Reservado (COW) - Número de Bloque: %d", query_id, nuevo_bloque);
        } else {
            // No necesitamos COW, podemos escribir directamente sobre el bloque actual
            bloque_fisico = bloque_fisico_anterior;
            necesita_escritura = true;
        }
    }

    // PASO 1: Escribir el bloque físico si es necesario
    if (necesita_escritura) {
        char ruta_bloque_fisico[PATH_MAX];
        snprintf(ruta_bloque_fisico, sizeof(ruta_bloque_fisico), "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_fisico);
        
        int fd = open(ruta_bloque_fisico, O_WRONLY);
        if (fd == -1) {
            log_error(logger, "## Query %u - Error abriendo bloque físico %d: %s", query_id, bloque_fisico, strerror(errno));
            
            // Si hicimos COW, liberar el bloque reservado
            if (necesita_cow) {
                storage_lock_bitmap();
                bitmap_clear_bit(bloque_fisico);
                storage_unlock_bitmap();
            }
            
            storage_release_file_tag_lock(file, tag, lock);
            metadata_destruir(meta);
            enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
            free(file); 
            free(tag); 
            free(contenido); 
            free(buffer_block); 
            if (md5_full) free(md5_full);
            return -1;
        }
        
        usleep(retardo_acceso_bloque_global);
        ssize_t written = write(fd, buffer_block, block_size);
        close(fd);
        
        if (written != block_size) {
            log_error(logger, "## Query %u - Escritura parcial del bloque: %zd/%d bytes", query_id, written, block_size);
            
            // Si hicimos COW, liberar el bloque reservado
            if (necesita_cow) {
                storage_lock_bitmap();
                bitmap_clear_bit(bloque_fisico);
                storage_unlock_bitmap();
            }
            
            storage_release_file_tag_lock(file, tag, lock);
            metadata_destruir(meta);
            enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
            free(file); 
            free(tag); 
            free(contenido); 
            free(buffer_block); 
            if (md5_full) free(md5_full);
            return -1;
        }
        
        // Actualizar hash index para este bloque físico
        storage_lock_hash();
        if (md5_full) hash_index_set(punto_montaje_global, bloque_fisico, md5_full, logger);
        storage_unlock_hash();
    }
    
    // PASO 2: Actualizar hard link lógico (siempre necesario)
    char ruta_logico[PATH_MAX];
    ruta_bloque_logico(ruta_logico, sizeof(ruta_logico), punto_montaje_global, file, tag, direccion_base);
    unlink(ruta_logico); // Eliminar link anterior
    
    char ruta_bfisico[PATH_MAX];
    ruta_bloque_fisico(ruta_bfisico, sizeof(ruta_bfisico), punto_montaje_global, bloque_fisico);
    
    if (link(ruta_bfisico, ruta_logico) == -1) {
        log_error(logger, "## Query %u - Hard link lógico falló: %s", query_id, strerror(errno));
        
        // Rollback si hicimos COW
        if (necesita_cow) {
            storage_lock_bitmap();
            bitmap_clear_bit(bloque_fisico);
            storage_unlock_bitmap();
        }
        
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file); 
        free(tag); 
        free(contenido); 
        free(buffer_block); 
        if (md5_full) free(md5_full);
        return -1;
    }
    
    log_info(logger, "##%u - %s:%s Se agregó el hard link del bloque lógico %u al bloque físico %d", query_id, file, tag, direccion_base, bloque_fisico);
    
    // PASO 3: Actualizar metadata con nuevo bloque físico
    meta->bloques[direccion_base] = bloque_fisico;
    
    // PASO 4: Si hicimos COW o deduplicación, liberar el bloque anterior si ya no tiene referencias
    if (bloque_fisico != bloque_fisico_anterior) {
        int nlink_prev = physical_block_nlink(punto_montaje_global, bloque_fisico_anterior, logger);
        // nlink == 1 significa que solo queda el archivo físico (no hay hard links lógicos)
        if (nlink_prev == 1) {
            storage_lock_bitmap();
            bitmap_clear_bit(bloque_fisico_anterior);
            storage_unlock_bitmap();
            
            storage_lock_hash();
            hash_index_remove(punto_montaje_global, bloque_fisico_anterior, logger);
            storage_unlock_hash();
            
            log_info(logger, "##%u - Bloque Físico Liberado - Número de Bloque: %d", query_id, bloque_fisico_anterior);
        }
    }
    
    // Guardar metadata actualizada
    metadata_escribir(punto_montaje_global, file, tag, meta, logger);
    
    if (md5_full) free(md5_full);
    
    log_info(logger, "##%u - Bloque Lógico Escrito %s:%s - Número de Bloque: %u", query_id, file, tag, direccion_base);
    
    // Liberar lock granular
    storage_release_file_tag_lock(file, tag, lock);
    metadata_destruir(meta);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    free(contenido);
    free(buffer_block);
    if (md5_full) free(md5_full);
    return 0;
}

/* int storage_handle_write(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // Deserializar PRIMERO para conocer file:tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    uint32_t direccion_base = buffer_read_uint32(paquete->buffer, &offset); // número de bloque lógico
    
    // Leer el tamaño del contenido y luego los datos binarios
    uint32_t tamanio_contenido = buffer_read_uint32(paquete->buffer, &offset);
    void* contenido = malloc(tamanio_contenido);
    if (!contenido) {
        log_error(logger, "## Query %u - Error allocating memory for WRITE content", query_id);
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
    
    // Adquirir lock granular para este File:Tag
    pthread_mutex_t* lock = storage_acquire_file_tag_lock(file, tag);
    
    usleep(retardo_operacion_global);
    
    // Leer metadata actual
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta) {
        log_error(logger, "## Query %u - No se pudo leer metadata de %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file);
        free(tag);
        free(contenido);
        return -1;
    }

    // Validar estado (no permitir escritura si COMMITED)
    if (meta->estado && strcmp(meta->estado, "COMMITED") == 0) {
        log_error(logger, "## Query %u - WRITE rechazado, estado=COMMITED %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag); free(contenido);
        return -1;
    }

    // No permitir expansión automática: direccion_base debe existir
    if (direccion_base >= meta->cantidad_bloques) {
        log_error(logger, "## Query %u - WRITE fuera de rango (bloque %u, cantidad_bloques=%d) %s:%s", query_id, direccion_base, meta->cantidad_bloques, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag); free(contenido);
        return -1;
    }

    // Preparar buffer de block_size para MD5 full-block (rellenar con '0' si contenido < block_size)
    void* buffer_block = calloc(block_size, 1);
    if (!buffer_block) {
        log_error(logger, "## Query %u - Error alocando memoria para buffer_block", query_id);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag); free(contenido);
        return -1;
    }
    size_t copy_bytes = (tamanio_contenido > (uint32_t)block_size) ? block_size : tamanio_contenido;
    memcpy(buffer_block, contenido, copy_bytes);
    // Calcular MD5 full-block
    storage_lock_hash();
    char* md5_full = calcular_md5_buffer_completo(buffer_block, block_size);
    int bloque_existente = (md5_full) ? buscar_bloque_por_md5(punto_montaje_global, md5_full, logger) : -1;
    storage_unlock_hash();
    
    
    int bloque_fisico_anterior = meta->bloques[direccion_base];
    int bloque_fisico = bloque_fisico_anterior;

    // Dedupe: si existe otro bloque físico con mismo MD5 y es distinto, reusar
    if (bloque_existente != -1 && bloque_existente != bloque_fisico_anterior) {
        bloque_fisico = bloque_existente;
        meta->bloques[direccion_base] = bloque_fisico;
        log_info(logger, "##%u - %s:%s Bloque Lógico %u deduplicado: %d -> %d", query_id, file, tag, direccion_base, bloque_fisico_anterior, bloque_fisico);
        // Liberar bloque anterior solo si nlink==1
        int nlink_prev = physical_block_nlink(punto_montaje_global, bloque_fisico_anterior, logger);
        if (nlink_prev == 2) { // uno lógico + uno físico antes de quitar el lógico
            // Tras unlink posterior se liberará; aquí no hacemos nada todavía
        }
    } else if (bloque_existente == -1) {
        // Ver si necesitamos COW (si el bloque actual tiene múltiples referencias)
        int nlink_actual = physical_block_nlink(punto_montaje_global, bloque_fisico_anterior, logger);
        if (nlink_actual > 2) { // más de un hard link lógico + el físico
            // Reservar nuevo bloque físico
            storage_lock_bitmap();
            int nuevo_bloque = bitmap_find_first_free();
            if (nuevo_bloque == -1) {
                storage_unlock_bitmap();
                log_error(logger, "## Query %u - No hay bloques libres (COW)", query_id);
                storage_release_file_tag_lock(file, tag, lock);
                metadata_destruir(meta);
                enviar_tipo_cliente(logger, socket_cliente, INVALID);
                free(file); free(tag); free(contenido); free(buffer_block); if (md5_full) free(md5_full);
                return -1;
            }
            bitmap_set_bit(nuevo_bloque);
            storage_unlock_bitmap();
            bloque_fisico = nuevo_bloque;
            meta->bloques[direccion_base] = nuevo_bloque;
            log_info(logger, "##%u - Bloque Físico Reservado (COW) - Número de Bloque: %d", query_id, nuevo_bloque);
        }
    }
    
    // Escribir si no deduplicamos (bloque_existente == -1) y (o hicimos COW)
    if (bloque_existente == -1 || bloque_fisico != bloque_fisico_anterior) {
        // Validar que el bloque físico sea válido
        if (bloque_fisico < 0 || bloque_fisico >= total_blocks) {
            log_error(logger, "## Query %u - Bloque físico inválido para escritura: %d (válidos: 0-%d)", 
                      query_id, bloque_fisico, total_blocks - 1);
            storage_release_file_tag_lock(file, tag, lock);
            metadata_destruir(meta);
            enviar_tipo_cliente(logger, socket_cliente, INVALID);
            free(file); free(tag); free(contenido); free(buffer_block); 
            if (md5_full) free(md5_full);
            return -1;
        }
        
        char ruta_bloque_fisico[PATH_MAX];
        ruta_bloque_fisico[0]='\0';
        ruta_bloque_fisico[0]='\0';
        ruta_bloque_fisico[0]='\0';
        snprintf(ruta_bloque_fisico, sizeof(ruta_bloque_fisico), "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_fisico);
        int fd = open(ruta_bloque_fisico, O_WRONLY);
        if (fd == -1) {
            log_error(logger, "## Query %u - Error abriendo bloque físico %d: %s", query_id, bloque_fisico, strerror(errno));
            storage_release_file_tag_lock(file, tag, lock);
            metadata_destruir(meta);
            enviar_tipo_cliente(logger, socket_cliente, INVALID);
            free(file); free(tag); free(contenido); free(buffer_block); if (md5_full) free(md5_full);
            return -1;
        }
        usleep(retardo_operacion_global);
        usleep(retardo_acceso_bloque_global);
        ssize_t written = write(fd, buffer_block, block_size);
        if (written != block_size) {
            log_error(logger, "## Query %u - Escritura parcial del bloque: %zd/%d bytes", 
                      query_id, written, block_size);
            close(fd);
            storage_release_file_tag_lock(file, tag, lock);
            metadata_destruir(meta);
            enviar_tipo_cliente(logger, socket_cliente, INVALID);
            free(file); free(tag); free(contenido); free(buffer_block); 
            if (md5_full) free(md5_full);
            return -1;
        }
        close(fd);
        // Actualizar hash index para este bloque físico
        storage_lock_hash();
        if (md5_full) hash_index_set(punto_montaje_global, bloque_fisico, md5_full, logger);
        storage_unlock_hash();
    }
    
    // Actualizar hard link lógico
    char ruta_logico[PATH_MAX];
    ruta_bloque_logico(ruta_logico, sizeof(ruta_logico), punto_montaje_global, file, tag, direccion_base);
    unlink(ruta_logico); // reemplazar
    char ruta_bfisico[PATH_MAX];
    ruta_bloque_fisico(ruta_bfisico, sizeof(ruta_bfisico), punto_montaje_global, bloque_fisico);
    if (link(ruta_bfisico, ruta_logico)==-1) {
        log_warning(logger, "## Query %u - Hard link lógico fallo: %s", query_id, strerror(errno));
    } else {
        log_info(logger, "##%u - %s:%s Hard link actualizado bloque lógico %u -> físico %d", query_id, file, tag, direccion_base, bloque_fisico);
    }
    
    // El tamaño no cambia (WRITE de bloque existente). Mantener meta->tamanio.
    
    // Guardar metadata actualizada
    metadata_escribir(punto_montaje_global, file, tag, meta, logger);
    if (md5_full) free(md5_full);
    
    log_info(logger, "##%u - Bloque Lógico Escrito %s:%s - Número de Bloque: %u", 
             query_id, file, tag, direccion_base);
    
    // Liberar lock granular
    storage_release_file_tag_lock(file, tag, lock);
    metadata_destruir(meta);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    free(contenido);
    free(buffer_block);
    return 0;
}
*/

int storage_handle_read(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // Validación inicial del paquete
    if (!paquete || !paquete->buffer || !paquete->buffer->stream) {
        log_error(logger, "## READ: Paquete inválido recibido (NULL)");
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        return -1;
    }
    
    // Deserializar PRIMERO para conocer file:tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    // Validar que file y tag no sean NULL
    if (!file || !tag) {
        log_error(logger, "## Query %u - READ: FILE o TAG NULL después de deserializar", query_id);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        if (file) free(file);
        if (tag) free(tag);
        return -1;
    }
    
    uint32_t direccion_base = buffer_read_uint32(paquete->buffer, &offset); // bloque lógico
    uint32_t tamanio = buffer_read_uint32(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - READ: %s:%s bloque = %u - tamaño = %u", query_id, file, tag, direccion_base, tamanio);
    
    // Adquirir lock granular para este File:Tag
    pthread_mutex_t* lock = storage_acquire_file_tag_lock(file, tag);
    
    usleep(retardo_operacion_global);
    
    // Leer metadata
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta || direccion_base >= meta->cantidad_bloques) {
        log_error(logger, "## Query %u - Bloque lógico %u fuera de rango para %s:%s", query_id, direccion_base, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        if (meta) metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, FILE_NO_ENCONTRADO);
        free(file);
        free(tag);
        return -1;
    }
    
    int bloque_fisico = meta->bloques[direccion_base];
    
    // Validar que el bloque físico sea válido
    if (bloque_fisico < 0 || bloque_fisico >= total_blocks) {
        log_error(logger, "## Query %u - Bloque físico inválido: %d (válidos: 0-%d)", query_id, bloque_fisico, total_blocks - 1);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file);
        free(tag);
        return -1;
    }
    
    // Validar que punto_montaje_global esté inicializado
    if (!punto_montaje_global) {
        log_error(logger, "## Query %u - punto_montaje_global es NULL (no inicializado)", query_id);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file);
        free(tag);
        return -1;
    }
    
    // Leer contenido del bloque físico
    char ruta_bloque[PATH_MAX];
    int snprintf_result = snprintf(ruta_bloque, sizeof(ruta_bloque), "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_fisico);

    // Después de construir ruta_bloque
    log_debug(logger, "Query %d: Intentando abrir bloque físico: '%s'", query_id, ruta_bloque);
    log_debug(logger, "Query %d: punto_montaje_global='%s', DIR_PHYSICAL='%s', bloque_fisico=%d", query_id, punto_montaje_global ? punto_montaje_global : "NULL", DIR_PHYSICAL, bloque_fisico);
    
    if (snprintf_result < 0 || snprintf_result >= PATH_MAX) {
        log_error(logger, "## Query %u - Error construyendo ruta del bloque (truncada o inválida)", query_id);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file);
        free(tag);
        return -1;
    }
    
    int fd = open(ruta_bloque, O_RDONLY);
    if (fd == -1) {
        log_error(logger, "## Query %u - Error abriendo bloque físico %d: %s (ruta completa: %s)", query_id, bloque_fisico, strerror(errno), ruta_bloque);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file);
        free(tag);
        return -1;
    }
    
    // Aplicar retardo de acceso a bloque
    usleep(retardo_acceso_bloque_global);
    
    // Leer hasta block_size o tamanio solicitado
    size_t bytes_a_leer = (tamanio > block_size) ? block_size : tamanio;
    void* contenido = malloc(bytes_a_leer);
    if (!contenido) {
        log_error(logger, "## Query %u - Error alocando memoria para el contenido de lectura", query_id);
        close(fd);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file);
        free(tag);
        return -1;
    }

    ssize_t leidos = read(fd, contenido, bytes_a_leer);
    close(fd);
    
    if (leidos != bytes_a_leer) {
        log_error(logger, "## Query %u - Lectura incompleta del bloque", query_id);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        free(contenido);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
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
    void* new_stream = realloc(resp_buffer->stream, resp_offset + bytes_a_leer);
    if (!new_stream) {
        log_error(logger, "## Query %u - Error en realloc del buffer de respuesta", query_id);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        free(contenido);
        free(resp_buffer->stream);
        free(resp_buffer);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_ERROR);
        free(file);
        free(tag);
        return -1;
    }
    resp_buffer->stream = new_stream;
    memcpy(resp_buffer->stream + resp_offset, contenido, bytes_a_leer);
    resp_offset += bytes_a_leer;
    resp_buffer->size = resp_offset;
    
    t_paquete* resp_paquete = crear_paquete(READ_RESPONSE, resp_buffer);
    enviar_paquete(logger, resp_paquete, socket_cliente);
    eliminar_paquete(resp_paquete);
    
    log_info(logger, "##%u - Bloque Lógico Leído %s:%s - Número de Bloque: %u", query_id, file, tag, direccion_base);
    
    // Liberar lock granular
    storage_release_file_tag_lock(file, tag, lock);
    metadata_destruir(meta);
    free(contenido);
    free(file);
    free(tag);
    return 0;
}

int storage_handle_tag(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // Deserializar PRIMERO para conocer ambos file:tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file_origen = buffer_read_string(paquete->buffer, &offset);
    char* tag_origen = buffer_read_string(paquete->buffer, &offset);
    char* file_destino = buffer_read_string(paquete->buffer, &offset);
    char* tag_destino = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - TAG: %s:%s -> %s:%s", 
             query_id, file_origen, tag_origen, file_destino, tag_destino);
    
    // PREVENCIÓN DE DEADLOCKS: Adquirir locks en orden lexicográfico
    // Crear claves para comparación
    char* key_origen = string_from_format("%s:%s", file_origen, tag_origen);
    char* key_destino = string_from_format("%s:%s", file_destino, tag_destino);
    
    pthread_mutex_t* lock_first = NULL;
    pthread_mutex_t* lock_second = NULL;
    char *file_first = NULL, *tag_first = NULL;
    char *file_second = NULL, *tag_second = NULL;
    
    // Determinar orden de adquisición (lexicográfico)
    int cmp = strcmp(key_origen, key_destino);
    if (cmp < 0) {
        // Origen primero, destino segundo
        lock_first = storage_acquire_file_tag_lock(file_origen, tag_origen);
        lock_second = storage_acquire_file_tag_lock(file_destino, tag_destino);
        file_first = file_origen; tag_first = tag_origen;
        file_second = file_destino; tag_second = tag_destino;
    } else if (cmp > 0) {
        // Destino primero, origen segundo
        lock_first = storage_acquire_file_tag_lock(file_destino, tag_destino);
        lock_second = storage_acquire_file_tag_lock(file_origen, tag_origen);
        file_first = file_destino; tag_first = tag_destino;
        file_second = file_origen; tag_second = tag_origen;
    } else {
        // Mismo File:Tag (caso edge: TAG a sí mismo, rechazar)
        log_error(logger, "## Query %u - TAG rechazado: origen == destino %s:%s", query_id, file_origen, tag_origen);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(key_origen); free(key_destino);
        free(file_origen); free(tag_origen); free(file_destino); free(tag_destino);
        return -1;
    }
    
    free(key_origen); free(key_destino);
    
    usleep(retardo_operacion_global);
    
    // Leer metadata del origen
    t_metadata* meta_origen = metadata_leer(punto_montaje_global, file_origen, tag_origen, logger);
    if (!meta_origen) {
        log_error(logger, "## Query %u - No se pudo leer metadata de origen %s:%s", 
                  query_id, file_origen, tag_origen);
        // Liberar locks en orden inverso
        storage_release_file_tag_lock(file_second, tag_second, lock_second);
        storage_release_file_tag_lock(file_first, tag_first, lock_first);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file_origen); free(tag_origen); free(file_destino); free(tag_destino);
        return -1;
    }
    
    // Comprobar que destino no exista
    char ruta_dest[PATH_MAX];
    struct stat sttmp;
    snprintf(ruta_dest, sizeof(ruta_dest), "%s/%s/%s/%s", punto_montaje_global, DIR_FILES, file_destino, tag_destino);
    if (stat(ruta_dest, &sttmp) == 0) {
        log_warning(logger, "## Query %u - TAG falla: destino ya existe %s:%s", query_id, file_destino, tag_destino);
        metadata_destruir(meta_origen);
        storage_release_file_tag_lock(file_second, tag_second, lock_second);
        storage_release_file_tag_lock(file_first, tag_first, lock_first);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file_origen); free(tag_origen); free(file_destino); free(tag_destino);
        return -1;
    }

    // Crear estructura de directorios destino
    char *ruta_file_dest=NULL, *ruta_tag_dest=NULL, *ruta_logical_dest=NULL;
    if (asprintf(&ruta_file_dest, "%s/%s/%s", punto_montaje_global, DIR_FILES, file_destino) < 0) ruta_file_dest=NULL;
    if (ruta_file_dest && asprintf(&ruta_tag_dest, "%s/%s", ruta_file_dest, tag_destino) < 0) ruta_tag_dest=NULL;
    if (ruta_tag_dest && asprintf(&ruta_logical_dest, "%s/logical_blocks", ruta_tag_dest) < 0) ruta_logical_dest=NULL;
    if (!ruta_file_dest || !ruta_tag_dest || !ruta_logical_dest) {
        log_error(logger, "## Query %u - Falla alloc rutas TAG", query_id);
        free(ruta_file_dest); free(ruta_tag_dest); free(ruta_logical_dest);
        metadata_destruir(meta_origen);
        storage_release_file_tag_lock(file_second, tag_second, lock_second);
        storage_release_file_tag_lock(file_first, tag_first, lock_first);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file_origen); free(tag_origen); free(file_destino); free(tag_destino);
        return -1;
    }
    mkdir(ruta_file_dest, 0777);
    mkdir(ruta_tag_dest, 0777);
    mkdir(ruta_logical_dest, 0777);
    
    // Copiar metadata (mismos bloques físicos, mismo tamaño)
    t_metadata meta_destino;
    meta_destino.cantidad_bloques = meta_origen->cantidad_bloques;
    meta_destino.tamanio = meta_origen->tamanio;
    meta_destino.estado = strdup("WORK_IN_PROGRESS");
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
        
        char ruta_bloque_fisico[PATH_MAX];
        snprintf(ruta_bloque_fisico, sizeof(ruta_bloque_fisico), "%s/%sblock%04d.dat", punto_montaje_global, DIR_PHYSICAL, bloque_fisico);
        char *ruta_logico_dest_final=NULL;
        if (asprintf(&ruta_logico_dest_final, "%s/%06d.dat", ruta_logical_dest, i) < 0) ruta_logico_dest_final=NULL;
        if (!ruta_logico_dest_final) {
            log_warning(logger, "## Query %u - Falla alloc ruta logica dest bloque %d", query_id, i);
            continue;
        }
        if (link(ruta_bloque_fisico, ruta_logico_dest_final) == -1) {
            log_warning(logger, "## Query %u - No se pudo crear hardlink para bloque %d: %s", 
                        query_id, i, strerror(errno));
        } else {
            log_info(logger, "##%u - %s:%s Se agregó el hard link del bloque lógico %d al bloque físico %d", 
                     query_id, file_destino, tag_destino, i, bloque_fisico);
        }
        free(ruta_logico_dest_final);
    }
    
    // Guardar metadata destino
    metadata_escribir(punto_montaje_global, file_destino, tag_destino, &meta_destino, logger);
    
    log_info(logger, "## %u - Tag creado %s:%s", 
             query_id, file_destino, tag_destino);
    
    // Liberar locks en orden inverso
    storage_release_file_tag_lock(file_second, tag_second, lock_second);
    storage_release_file_tag_lock(file_first, tag_first, lock_first);
    
    metadata_destruir(meta_origen);
    if (meta_destino.bloques) free(meta_destino.bloques);
    if (meta_destino.estado) free(meta_destino.estado);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file_origen);
    free(tag_origen);
    free(file_destino);
    free(tag_destino);
    free(ruta_file_dest); free(ruta_tag_dest); free(ruta_logical_dest);
    return 0;
}

int storage_handle_commit(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // Deserializar PRIMERO para conocer file:tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);

    log_info(logger, "## Query %u - COMMIT: %s:%s", query_id, file, tag);

    // Adquirir lock granular para este File:Tag
    pthread_mutex_t* lock = storage_acquire_file_tag_lock(file, tag);
    
    usleep(retardo_operacion_global);

    // Leer metadata
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (!meta) {
        log_error(logger, "## %u - No se pudo leer metadata en COMMIT %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        enviar_tipo_cliente(logger, socket_cliente, INVALID);
        free(file); free(tag);
        return -1;
    }

    // Si ya está COMMITED, devolver OK
    if (meta->estado && strcmp(meta->estado, "COMMITED") == 0) {
        log_info(logger, "## %u - COMMIT ignorado, ya COMMITED %s:%s", query_id, file, tag);
        storage_release_file_tag_lock(file, tag, lock);
        metadata_destruir(meta);
        free(file); free(tag);
        enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
        return 0;
    }

    // Por cada bloque lógico, dedupe por MD5 full-block
    for (int i=0;i<meta->cantidad_bloques;i++) {
        int bf = meta->bloques[i];
        if (bf < 0) continue;

        char ruta_bfisico[PATH_MAX];
        ruta_bloque_fisico(ruta_bfisico, sizeof(ruta_bfisico), punto_montaje_global, bf);
        
        // Leer bloque completo
        int fd = open(ruta_bfisico, O_RDONLY);
        if (fd == -1) {
            log_warning(logger, "## %u - No se pudo abrir bloque físico %d en COMMIT: %s", query_id, bf, strerror(errno));
            continue;
        }

        void* buf = malloc(block_size);
        ssize_t rd = read(fd, buf, block_size);
        close(fd);

        if (rd != block_size) { free(buf); continue; }

        char* md5 = calcular_md5_buffer_completo(buf, block_size);
        if (!md5) { 
            free(buf); 
            continue; 
        }

        storage_lock_bitmap();
        storage_lock_hash();

        int match = buscar_bloque_por_md5(punto_montaje_global, md5, logger);

        if (md5 && match != -1 && match != bf) {
            // Deduplicación
            char ruta_logico[PATH_MAX];
            ruta_bloque_logico(ruta_logico, sizeof(ruta_logico), punto_montaje_global, file, tag, i);
            unlink(ruta_logico);
            
            char ruta_match[PATH_MAX];
            ruta_bloque_fisico(ruta_match, sizeof(ruta_match), punto_montaje_global, match);
            
            if (link(ruta_match, ruta_logico) == 0) {
                meta->bloques[i] = match;
                log_info(logger, "## %u - %s:%s Bloque Lógico %d deduplicado: %d -> %d", query_id, file, tag, i, bf, match);
                
                int nlink_prev = physical_block_nlink(punto_montaje_global, bf, logger);
                if (nlink_prev == 1) {
                    bitmap_clear_bit(bf);
                    hash_index_remove(punto_montaje_global, bf, logger);
                    log_info(logger, "## %u - Bloque Físico Liberado - Número de Bloque: %d", query_id, bf);
                }
            }
        } else {
        // Asegurar hash index actualizado
        hash_index_set(punto_montaje_global, bf, md5, logger);
        }

        storage_unlock_hash();
        storage_unlock_bitmap();
        
        free(md5);
        free(buf);
    }

    // Setear estado a COMMITED
    if (meta->estado) free(meta->estado);
    meta->estado = strdup("COMMITED");
    metadata_escribir(punto_montaje_global, file, tag, meta, logger);

    log_info(logger, "## %u - Commit de File:Tag %s:%s", query_id, file, tag);

    // Liberar lock granular
    storage_release_file_tag_lock(file, tag, lock);
    metadata_destruir(meta);
    free(file);
    free(tag);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_flush(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // FLUSH se ejecuta implícitamente previo a COMMIT o desalojo (Worker lo invoca)
    usleep(retardo_operacion_global);
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "## %u - FLUSH: %s:%s", query_id, file, tag);
    log_info(logger, "##%u - Flush de File:Tag %s:%s", query_id, file, tag);
    
    free(file);
    free(tag);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}

int storage_handle_delete(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // Deserializar PRIMERO para conocer file:tag
    int offset = 0;
    uint32_t query_id = buffer_read_uint32(paquete->buffer, &offset);
    char* file = buffer_read_string(paquete->buffer, &offset);
    char* tag = buffer_read_string(paquete->buffer, &offset);
    
    log_info(logger, "## Query %u - DELETE: %s:%s", query_id, file, tag);
    
    // Adquirir lock granular para este File:Tag
    pthread_mutex_t* lock = storage_acquire_file_tag_lock(file, tag);
    
    usleep(retardo_operacion_global);
    
    // Leer metadata para obtener bloques a liberar
    t_metadata* meta = metadata_leer(punto_montaje_global, file, tag, logger);
    if (meta) {
        for (int i=0;i<meta->cantidad_bloques;i++) {
            int bf = meta->bloques[i];
            if (bf == -1) continue;
            char ruta_logico[PATH_MAX];
            ruta_bloque_logico(ruta_logico, sizeof(ruta_logico), punto_montaje_global, file, tag, i);
            unlink(ruta_logico);
            log_info(logger, "##%u - %s:%s Se eliminó hard link delete bloque lógico %d -> físico %d", query_id, file, tag, i, bf);
            int nlink = physical_block_nlink(punto_montaje_global, bf, logger);
            if (nlink == 1) { // último enlace físico
                storage_lock_bitmap();
                bitmap_clear_bit(bf);
                storage_unlock_bitmap();
                storage_lock_hash();
                hash_index_remove(punto_montaje_global, bf, logger);
                storage_unlock_hash();
                log_info(logger, "##%u - Bloque Físico Liberado - Número de Bloque: %d", query_id, bf);
            }
        }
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
    
    // Liberar lock granular
    storage_release_file_tag_lock(file, tag, lock);
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    
    free(file);
    free(tag);
    return 0;
}

int storage_handle_end(t_log* logger, int socket_cliente, t_paquete* paquete) {
    // END no requiere acción en Storage
    usleep(retardo_operacion_global);
    log_info(logger, "## END recibido");
    enviar_tipo_cliente(logger, socket_cliente, OPERATION_OK);
    return 0;
}
