#include "query_interpreter.h"
// #include <storage_operations.h>


// ==================== PARSEO DE INSTRUCCIONES ====================

t_instruccion* parsear_instruccion(char* linea) {
    
    if (linea == NULL || strlen(linea) == 0) return NULL;
    
    // Eliminar espacios y saltos de línea
    char* linea_limpia = strdup(linea);
    string_trim(&linea_limpia);
    
    if (strlen(linea_limpia) == 0){
        free(linea_limpia);
        return NULL;
    }
    
    t_instruccion* inst = malloc(sizeof(t_instruccion));
    memset(inst, 0, sizeof(t_instruccion));
    
    char** tokens = string_split(linea_limpia, " ");
    if (tokens[0] == NULL) {
        free(inst);
        free(linea_limpia);
        return NULL;
    }
    
    inst->tipo = identificar_operacion(tokens[0]);
    
    switch (inst->tipo) {
        case CREATE: 
        case COMMIT:
        case FLUSH:
        case DELETE: {
            // CREATE/COMMIT/FLUSH/DELETE <NOMBRE_FILE>:<TAG>
            if (tokens[1] != NULL) {
                char** file_tag = string_split(tokens[1], ":");
                if (file_tag[0] != NULL && file_tag[1] != NULL) {
                    inst->file_origen = strdup(file_tag[0]);
                    inst->tag_origen = strdup(file_tag[1]);
                }
                string_iterate_lines(file_tag, (void*)free);
                free(file_tag);
            }
            break;
        }
        
        case TRUNCATE: {
            // TRUNCATE <NOMBRE_FILE>:<TAG> <TAMAÑO>
            if (tokens[1] != NULL && tokens[2] != NULL) {
                char** file_tag = string_split(tokens[1], ":");
                if (file_tag[0] != NULL && file_tag[1] != NULL) {
                    inst->file_origen = strdup(file_tag[0]);
                    inst->tag_origen = strdup(file_tag[1]);
                }
                inst->tamanio = atoi(tokens[2]);
                string_iterate_lines(file_tag, (void*)free);
                free(file_tag);
            }
            break;
        }
        
        case WRITE: {
            // WRITE <NOMBRE_FILE>:<TAG> <DIRECCIÓN BASE> <CONTENIDO>
            if (tokens[1] != NULL && tokens[2] != NULL && tokens[3] != NULL) {
                char** file_tag = string_split(tokens[1], ":");
                if (file_tag[0] != NULL && file_tag[1] != NULL) {
                    inst->file_origen = strdup(file_tag[0]);
                    inst->tag_origen = strdup(file_tag[1]);
                }
                inst->direccion_base = atoi(tokens[2]);
                inst->contenido = strdup(tokens[3]);
                string_iterate_lines(file_tag, (void*)free);
                free(file_tag);
            }
            break;
        }
        
        case READ: {
            // READ <NOMBRE_FILE>:<TAG> <DIRECCIÓN BASE> <TAMAÑO>
            if (tokens[1] != NULL && tokens[2] != NULL && tokens[3] != NULL) {
                char** file_tag = string_split(tokens[1], ":");
                if (file_tag[0] != NULL && file_tag[1] != NULL) {
                    inst->file_origen = strdup(file_tag[0]);
                    inst->tag_origen = strdup(file_tag[1]);
                }
                inst->direccion_base = atoi(tokens[2]);
                inst->tamanio = atoi(tokens[3]);
                string_iterate_lines(file_tag, (void*)free);
                free(file_tag);
            }
            break;
        }
        
        case TAG: {
            // TAG <NOMBRE_FILE_ORIGEN>:<TAG_ORIGEN> <NOMBRE_FILE_DESTINO>:<TAG_DESTINO>
            if (tokens[1] != NULL && tokens[2] != NULL) {
                char** file_tag_origen = string_split(tokens[1], ":");
                char** file_tag_destino = string_split(tokens[2], ":");
                if (file_tag_origen[0] != NULL && file_tag_origen[1] != NULL) {
                    inst->file_origen = strdup(file_tag_origen[0]);
                    inst->tag_origen = strdup(file_tag_origen[1]);
                }
                if (file_tag_destino[0] != NULL && file_tag_destino[1] != NULL) {
                    inst->file_destino = strdup(file_tag_destino[0]);
                    inst->tag_destino = strdup(file_tag_destino[1]);
                }
                string_iterate_lines(file_tag_origen, (void*)free);
                string_iterate_lines(file_tag_destino, (void*)free);
                free(file_tag_origen);
                free(file_tag_destino);
            }
            break;
        }
        
        case END:
            // No requiere parámetros
            break;
            
        default:
            inst->tipo = INVALID;
            break;
    }
    
    string_iterate_lines(tokens, (void*)free);
    free(tokens);
    
    return inst;
}

// ==================== SERIALIZACION DE INSTRUCCIONES ====================

t_buffer* serializar_instruccion(t_instruccion* inst, uint32_t query_id){

    uint32_t size = calcular_tamanio_instruccion(inst);
    t_buffer* buffer = buffer_create(size);
    int offset = 0;

    buffer_add_uint32(buffer, &offset, query_id);

    switch (inst->tipo) {
        case CREATE:
        case COMMIT:
        case FLUSH:
        case DELETE:
            buffer_add_string(buffer, &offset, inst->file_origen);
            buffer_add_string(buffer, &offset, inst->tag_origen);
            break;

        case TRUNCATE:
            buffer_add_string(buffer, &offset, inst->file_origen);
            buffer_add_string(buffer, &offset, inst->tag_origen);
            buffer_add_uint32(buffer, &offset, inst->tamanio);
            break;

        case WRITE:
            buffer_add_string(buffer, &offset, inst->file_origen);
            buffer_add_string(buffer, &offset, inst->tag_origen);
            buffer_add_uint32(buffer, &offset, inst->direccion_base);
            buffer_add_string(buffer, &offset, inst->contenido);
            break;

        case READ:
            buffer_add_string(buffer, &offset, inst->file_origen);
            buffer_add_string(buffer, &offset, inst->tag_origen);
            buffer_add_uint32(buffer, &offset, inst->direccion_base);
            buffer_add_uint32(buffer, &offset, inst->tamanio);
            break;

        case TAG:
            buffer_add_string(buffer, &offset, inst->file_origen);
            buffer_add_string(buffer, &offset, inst->tag_origen);
            buffer_add_string(buffer, &offset, inst->file_destino);
            buffer_add_string(buffer, &offset, inst->tag_destino);
            break;

        case END:
        case INVALID:
        default:
            break;
    }

    return buffer;
}

uint32_t calcular_tamanio_instruccion(t_instruccion* inst) {

    uint32_t tamanio = 0;

    // Tamaño base: query_id + tipo de instruccion
    tamanio += sizeof(uint32_t); // query_id
    tamanio += sizeof(uint32_t); // tipo instruccion
    
    switch(inst->tipo) {
        case CREATE:
        case COMMIT:
        case FLUSH:
        case DELETE:
            // <NOMBRE_FILE>:<TAG>
            tamanio += sizeof(uint32_t) * 2 + strlen(inst->file_origen) + strlen(inst->tag_origen) + 2;
            break;
        case TRUNCATE:
            // <NOMBRE_FILE>:<TAG> <TAMAÑO>
            tamanio += sizeof(uint32_t) * 3 + strlen(inst->file_origen) + strlen(inst->tag_origen) + 2;
            break;
        case WRITE:
            // <NOMBRE_FILE>:<TAG> <DIRECCION_BASE> <CONTENIDO>
            tamanio += sizeof(u_int32_t) * 4 + strlen(inst->file_origen) + strlen(inst->tag_origen) + strlen(inst->contenido) + 3;
            break;
        case READ:
            // <NOMBRE_FILE>:<TAG> <DIRECCION_BASE> <TAMAÑO>
            tamanio += sizeof(uint32_t) * 4 + strlen(inst->file_origen) + strlen(inst->tag_origen) + 2;
            break;
        case TAG:
            // <FILE_ORIGEN>:<TAG_ORIGEN> <FILE_DESTINO>:<TAG_DESTINO>
            tamanio += sizeof(uint32_t) * 4 + strlen(inst->file_origen) + strlen(inst->tag_origen) + strlen(inst->file_destino) + strlen(inst->tag_destino) + 4;
            break;
        case END:
            // SIN PARAMETROS
            break;
        default:
            // solo query_id y tipo instruccion
    }

    return tamanio;
}

// ==================== ENVIO DE INSTRUCCIONES AL STORAGE ====================

op_code_t enviar_instruccion_storage(t_log* logger, t_instruccion* inst, uint32_t query_id, int conexion_storage) {
    
    log_debug(logger, "Query %d: Enviando operación %s al Storage para %s:%s", query_id, operacion_to_string(inst->tipo), inst->file_origen, inst->tag_origen);
    
    // Serializamos la instrucción
    t_buffer* buffer = serializar_instruccion(inst, query_id);
    
    // Creamos el paquete con el tipo de operación correspondiente y lo enviamos a Storage
    t_paquete* paquete = crear_paquete(inst->tipo, buffer);
    enviar_paquete(logger, paquete, conexion_storage);
    eliminar_paquete(paquete);

    // Recibimos respuesta del Storage
    t_paquete* resp = recibir_paquete(logger, conexion_storage);
    if (!resp) {
        log_error(logger, "## Query %d: Storage no respondió a operación %s para %s:%s. Desconexión detectada.", query_id, operacion_to_string(inst->tipo), inst->file_origen, inst->tag_origen);
        return OPERATION_ERROR;
    }

    op_code_t resultado = resp->codigo_operacion;

    if (resultado != OPERATION_OK) {
        log_error(logger, "## Query %d: Storage devolvió ERROR (op_code = %d | %s) en operación %s para %s:%s", query_id, resultado, storage_error_to_string(resultado), operacion_to_string(inst->tipo), inst->file_origen, inst->tag_origen);
        eliminar_paquete(resp);
        return resultado; // Propagamos el código de error específico
    }

    eliminar_paquete(resp);
    return resultado;

}

// ==================== ENVIO DE BLOQUE BINARIO AL STORAGE ====================

bool enviar_write_bloque_storage(t_log* logger, int fd_storage, uint32_t query_id, char* file, char* tag, uint32_t numero_bloque, uint32_t tamanio, void* contenido) {
    
    log_info(logger, "Query %d: Escribiendo bloque %d de %s:%s en Storage (%u bytes)", query_id, numero_bloque, file, tag, tamanio);
    
    /*// Calcular tamaño del buffer
    // query_id (4) + tipo (4) + num_bloque (4) + tamanio (4) = 16 bytes
    // + file (4 + strlen + 1) + tag (4 + strlen + 1) + contenido (tamanio)
    uint32_t buffer_size = sizeof(uint32_t) * 4 +                           // query_id, tipo, num_bloque, tamanio
                          sizeof(uint32_t) + strlen(file) + 1 +              // file (length + string)
                          sizeof(uint32_t) + strlen(tag) + 1 +               // tag (length + string)
                          tamanio;                                            // contenido binario
    */

    // Armamos tamaño buffer con query_id, file, tag, numero_bloque, tamanio, contenido
    uint32_t buffer_size = sizeof(uint32_t) * 3 +                           // query_id, numero_bloque, tamanio
                          sizeof(uint32_t) + strlen(file) + 1 +              
                          sizeof(uint32_t) + strlen(tag) + 1 +               
                          tamanio;

    t_buffer* buffer = buffer_create(buffer_size);
    int offset = 0;
    
    // Serializar campos básicos
    buffer_add_uint32(buffer, &offset, query_id);
    // buffer_add_uint32(buffer, &offset, WRITE);
    buffer_add_string(buffer, &offset, file);
    buffer_add_string(buffer, &offset, tag);
    buffer_add_uint32(buffer, &offset, numero_bloque);  // direccion base
    buffer_add_uint32(buffer, &offset, tamanio);        // Tamaño del contenido
    
    // Agregar contenido binario
    buffer->stream = realloc(buffer->stream, offset + tamanio);
    if (!buffer->stream) {
        log_error(logger, "## Query %u - Error en realloc del buffer de WRITE", query_id);
        free(buffer);
        return false;
    }
    memcpy(buffer->stream + offset, contenido, tamanio);
    offset += tamanio;
    buffer->size = offset;
    
    // Enviar paquete
    t_paquete* paquete = crear_paquete(WRITE, buffer);
    enviar_paquete(logger, paquete, fd_storage);
    eliminar_paquete(paquete);
    
    // Recibir confirmación
    t_paquete* resp = recibir_paquete(logger, fd_storage);
    
    if (!resp) {
        log_error(logger, "## Query %d: Storage no respondió al escribir bloque %d de %s:%s. Desconexión detectada.", query_id, numero_bloque, file, tag);
        return false;
    }

    if (resp->codigo_operacion == LIMITE_EXCEDIDO) {
        log_error(logger, "## Query %d: ERROR - Escritura fuera de límite en %s:%s, bloque %d", query_id, file, tag, numero_bloque);
        eliminar_paquete(resp);
        return false;
    }
    
    if (resp->codigo_operacion != OPERATION_OK) {
        log_error(logger, "## Query %d: Storage devolvió error (op_code=%d) al escribir bloque %d de %s:%s", query_id, resp->codigo_operacion, numero_bloque, file, tag);
        eliminar_paquete(resp);
        return false;
    }

    log_info(logger, "## Query %d: Bloque %d de %s:%s escrito exitosamente en Storage", query_id, numero_bloque, file, tag);
    eliminar_paquete(resp);
    return true;
}

// ==================== DESTRUCCION DE INSTRUCCIONES ====================

void instruccion_destruir(t_instruccion* inst) {
    if (inst == NULL) return;
    
    if (inst->file_origen) free(inst->file_origen);
    if (inst->tag_origen) free(inst->tag_origen);
    if (inst->file_destino) free(inst->file_destino);
    if (inst->tag_destino) free(inst->tag_destino);
    if (inst->contenido) free(inst->contenido);
    
    free(inst);
}

// ==================== CONTEXTO DE QUERY ====================

t_contexto_query* query_crear_contexto(uint32_t query_id, char* path_query, uint32_t pc, t_log* logger, t_memoria_interna* memoria, int fd_master, int fd_storage, t_estado_compartido* estado) {
    
    t_contexto_query* contexto = malloc(sizeof(t_contexto_query));
    
    contexto->query_id = query_id;
    contexto->path_query = strdup(path_query);
    contexto->pc = pc;
    contexto->instrucciones = list_create();
    contexto->finalizada = false;
    contexto->desalojada = false;
    contexto->codigo_error = OPERATION_OK;
    contexto->logger = logger;
    contexto->memoria = memoria;
    contexto->fd_master = fd_master;
    contexto->fd_storage = fd_storage;
    contexto->estado = estado;
    
    if (!query_cargar_instrucciones(contexto)) {
        log_error(logger, "Query %d: Error al cargar instrucciones del archivo", query_id);
        query_destruir_contexto(contexto);
        return NULL;
    }
    
    return contexto;
}

bool query_cargar_instrucciones(t_contexto_query* contexto) {
    
    FILE* archivo = fopen(contexto->path_query, "r");
    if (archivo == NULL) {
        log_error(contexto->logger, "Query %d: No se pudo abrir el archivo %s", contexto->query_id, contexto->path_query);
        return false;
    }
    
    char linea[512];
    while (fgets(linea, sizeof(linea), archivo) != NULL) {
        t_instruccion* inst = parsear_instruccion(linea);
        if (inst != NULL && inst->tipo != INVALID) {
            list_add(contexto->instrucciones, inst);
        }
    }
    
    fclose(archivo);
    
    log_debug(contexto->logger, "Query %d: Se cargaron %d instrucciones", contexto->query_id, list_size(contexto->instrucciones));
    
    return true;

}

void query_destruir_contexto(t_contexto_query* contexto) {
    
    if (contexto == NULL) return;
    
    free(contexto->path_query);
    list_destroy_and_destroy_elements(contexto->instrucciones, (void*)instruccion_destruir);
    free(contexto);
}

// ==================== EJECUCIÓN DE QUERY ====================

void query_ejecutar(t_contexto_query* contexto) {
    
    int total_instrucciones = list_size(contexto->instrucciones);
    
    while (contexto->pc < total_instrucciones && !contexto->finalizada && !contexto->desalojada) {
        
        t_instruccion* inst = list_get(contexto->instrucciones, contexto->pc);
        
        // LOG OBLIGATORIO - FETCH INSTRUCCIÓN
        log_info(contexto->logger, "## Query %d: FETCH - Program Counter: %d - %s", contexto->query_id, contexto->pc, operacion_to_string(inst->tipo));
        
        // Ejecutar instrucción según su tipo
        bool exito = true;
        switch (inst->tipo) {
            case CREATE:
                exito = ejecutar_create(contexto, inst);
                break;
            case TRUNCATE:
                exito = ejecutar_truncate(contexto, inst);
                break;
            case WRITE:
                exito = ejecutar_write(contexto, inst);
                break;
            case READ:
                exito = ejecutar_read(contexto, inst);
                break;
            case TAG:
                exito = ejecutar_tag(contexto, inst);
                break;
            case COMMIT:
                exito = ejecutar_commit(contexto, inst);
                break;
            case FLUSH:
                exito = ejecutar_flush(contexto, inst);
                break;
            case DELETE:
                exito = ejecutar_delete(contexto, inst);
                break;
            case END:
                exito = ejecutar_end(contexto, inst);
                break;
            default:
                log_error(contexto->logger, "Query %d: Instrucción inválida en PC = %d", contexto->query_id, contexto->pc);
                contexto->finalizada = true;
                exito = false;
                break;
        }

        if (!exito) {
            log_error(contexto->logger, "Query %d: Error - Abortando query", contexto->query_id);
            contexto->finalizada = true;
            break;
        }
        
        if (exito && !contexto->finalizada && !contexto->desalojada) {
            // LOG OBLIGATORIO - INSTRUCCIÓN REALIZADA
            log_info(contexto->logger, "## Query %d: - Instrucción realizada: %s", contexto->query_id, operacion_to_string(inst->tipo));
            contexto->pc++;

            // Después de cada instrucción, verificamos si hay solicitud de desalojo
            pthread_mutex_lock(&contexto->estado->mutex);
            bool desalojo_solicitado = contexto->estado->solicitud_desalojo;
            pthread_mutex_unlock(&contexto->estado->mutex);
            
            if (desalojo_solicitado) {
                log_info(contexto->logger, "Solicitud de desalojo detectada.");
                query_desalojar(contexto);
                break; // Salimos del loop de ejecución
            }

        }
    }
}

uint32_t query_desalojar(t_contexto_query* contexto) {
    
    contexto->desalojada = true;

    // Ejecutamos la instrucción FLUSH de forma implicita de todos los File:Tag modificados antes del desalojo
    for (int i = 0; i < list_size(contexto->memoria->tablas_paginas); i++) {
        t_tabla_paginas* tabla = list_get(contexto->memoria->tablas_paginas, i);
        
        bool tiene_modificadas = false;
        for (int j = 0; j < list_size(tabla->paginas); j++) {
            t_pagina* pagina = list_get(tabla->paginas, j);
            if (pagina->presente && pagina->modificada) {
                tiene_modificadas = true;
                break;
            }
        }

        if (tiene_modificadas) {
            log_debug(contexto->logger, "Query %d: Ejecutando FLUSH implícito para %s:%s antes de desalojo", contexto->query_id, tabla->file_tag->nombre_file, tabla->file_tag->tag);
            
            // Llamamos a la función
            bool flush_exitoso = ejecutar_flush_file_tag(contexto, tabla->file_tag->nombre_file, tabla->file_tag->tag);
            
            if (!flush_exitoso) {
                log_warning(contexto->logger, "Query %d: FLUSH implícito falló para %s:%s durante desalojo. Pueden haberse perdido cambios no persistidos.", contexto->query_id, tabla->file_tag->nombre_file, tabla->file_tag->tag);
                // No retornamos error aquí porque el desalojo debe continuar y el Master necesita recibir el PC actualizado
            }
        }
    }

    // LOG OBLIGATORIO - DESALOJO DE QUERY
    log_info(contexto->logger, "## Query %d: Desalojada por pedido del Master", contexto->query_id);
    return contexto->pc;
}

// ==================== EJECUCIÓN DE INSTRUCCIONES ====================

bool ejecutar_create(t_contexto_query* ctx, t_instruccion* inst) {
    
    op_code_t resultado = enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
    
    if (resultado != OPERATION_OK) {
        ctx->codigo_error = resultado;  // Guardamos el código de error
        return false;
    }
    
    return true;
}

bool ejecutar_truncate(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Validamos que el tamaño sea múltiplo del tamaño de bloque
    if (inst->tamanio % ctx->memoria->tam_pagina != 0) {
        log_error(ctx->logger, "Query %d: ERROR - TRUNCATE con tamaño inválido. El tamaño %u no es múltiplo del tamaño de bloque %u para %s:%s",
                  ctx->query_id, 
                  inst->tamanio, 
                  ctx->memoria->tam_pagina,
                  inst->file_origen, 
                  inst->tag_origen);
        ctx->codigo_error = OPERATION_ERROR;
        return false;
    }

    // Informamos que el tamaño es correcto
    log_debug(ctx->logger, "Query %d: Validación exitosa - Tamaño %u es múltiplo de %u", ctx->query_id, inst->tamanio, ctx->memoria->tam_pagina);

    op_code_t resultado = enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
    
    if (resultado != OPERATION_OK) {
        ctx->codigo_error = resultado;
        return false;
    }
    
    return true;
}

bool ejecutar_write(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Crear File:Tag
    t_file_tag* file_tag = file_tag_crear(inst->file_origen, inst->tag_origen);
    
    // Escribir en memoria interna
    uint32_t tamanio = strlen(inst->contenido);
    bool exito = memoria_escribir(ctx->memoria, file_tag, inst->direccion_base, inst->contenido, tamanio, ctx->query_id, ctx->fd_storage);
    
    file_tag_destruir(file_tag);

    if (!exito) {
        log_error(ctx->logger, "Query %d: Error al escribir en memoria para %s:%s", ctx->query_id, inst->file_origen, inst->tag_origen);
        ctx->codigo_error = OPERATION_ERROR; // Propagar error genérico al Master
        return false;
    }
    
    return true;
}

bool ejecutar_read(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Crear File:Tag
    t_file_tag* file_tag = file_tag_crear(inst->file_origen, inst->tag_origen);
    
    // Leer de memoria interna
    void* contenido = memoria_leer(ctx->memoria, file_tag, inst->direccion_base, inst->tamanio, ctx->query_id, ctx->fd_storage);
    
    if (contenido == NULL) {
        log_error(ctx->logger, "Query %d: Error al leer de memoria", ctx->query_id);
        ctx->codigo_error = OPERATION_ERROR; // Propagar error genérico al Master
        file_tag_destruir(file_tag);
        return false;
    }

    // Enviar contenido leído al Master
    enviar_lectura_master(ctx->fd_master, ctx->query_id, inst->file_origen, inst->tag_origen, contenido, inst->tamanio, ctx->logger);
    
    free(contenido);
    file_tag_destruir(file_tag);

    return true;
}

bool ejecutar_tag(t_contexto_query* ctx, t_instruccion* inst) {
    
    op_code_t resultado = enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
    
    if (resultado != OPERATION_OK) {
        ctx->codigo_error = resultado;
        return false;
    }
    
    return true;
}

bool ejecutar_commit(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Primero ejecutamos FLUSH implícito
    if (!ejecutar_flush(ctx, inst)) return false;
    
    // Luego enviamos COMMIT al Storage

    op_code_t resultado = enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
    
    if (resultado != OPERATION_OK) {
        ctx->codigo_error = resultado;
        return false;
    }
    
    return true;
}

bool ejecutar_flush(t_contexto_query* ctx, t_instruccion* inst) {
    
    return ejecutar_flush_file_tag(ctx, inst->file_origen, inst->tag_origen);
}

bool ejecutar_flush_file_tag(t_contexto_query* ctx, char* file, char* tag){

    log_info(ctx->logger, "Query %d: Ejecutando FLUSH para %s:%s", ctx->query_id, file, tag);
    
    // Obtener tabla de páginas del File:Tag
    t_file_tag* file_tag = file_tag_crear(file, tag);
    t_tabla_paginas* tabla = memoria_obtener_tabla(ctx->memoria, file_tag);
    
    if (tabla == NULL) {
        log_debug(ctx->logger, "Query %d: No existe tabla de páginas para %s:%s", ctx->query_id, file, tag);
        file_tag_destruir(file_tag);
        return true;
    }
    
    int paginas_modificadas = 0;
    for (int i = 0; i < list_size(tabla->paginas); i++) {
        t_pagina* pagina = list_get(tabla->paginas, i);
        if (pagina->presente && pagina->modificada) paginas_modificadas++;
    }

    log_debug(ctx->logger, "Query %d: Se encontraron %d páginas modificadas en %s:%s", ctx->query_id, paginas_modificadas, file, tag);

    // Recorrer todas las páginas y escribir las modificadas en Storage
    for (int i = 0; i < list_size(tabla->paginas); i++) {
        t_pagina* pagina = list_get(tabla->paginas, i);
        
        if (pagina->presente && pagina->modificada) {
            // Obtener el contenido de la página desde el marco de memoria
            uint32_t numero_marco = pagina->numero_marco;
            void* contenido = ctx->memoria->marcos[numero_marco]->contenido;
            
            log_debug(ctx->logger, "Query %d: Persistiendo bloque %d de %s:%s (marco %d)", ctx->query_id, pagina->numero_pagina, file, tag, numero_marco);
            
            if(!enviar_write_bloque_storage(ctx->logger, ctx->fd_storage, ctx->query_id, file, tag, pagina->numero_pagina, ctx->memoria->tam_pagina, contenido)) {
                log_error(ctx->logger, "Query %d: La instrucción FLUSH falló al escribir bloque %d", ctx->query_id, pagina->numero_pagina);
                file_tag_destruir(file_tag);
                return false;
            }
            
            // Marcar página como no modificada (ya está persistida)
            pagina->modificada = false;
            pagina->modificacion = 0;
        }
    }
    
    log_info(ctx->logger, "Query %d: FLUSH completado exitosamente para %s:%s. %d bloques escritos.", ctx->query_id, file, tag, paginas_modificadas);
    
    file_tag_destruir(file_tag);
    return true;

}

bool ejecutar_delete(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Liberar marcos de memoria asociados al File:Tag
    t_file_tag* file_tag = file_tag_crear(inst->file_origen, inst->tag_origen);
    memoria_liberar_marcos_file_tag(ctx->memoria, file_tag, ctx->query_id);
    file_tag_destruir(file_tag);
    
    // Enviar DELETE al storage
    op_code_t resultado = enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
    
    if (resultado != OPERATION_OK) {
        ctx->codigo_error = resultado;
        return false;
    }
    
    return true;
}

bool ejecutar_end(t_contexto_query* ctx, t_instruccion* inst) { 
    log_trace(ctx->logger, "Query %d: Ejecutando END", ctx->query_id);

    // LOG OBLIGATORIO - INSTRUCCIÓN REALIZADA
    log_info(ctx->logger, "## Query %d: - Instrucción realizada: END", ctx->query_id);

    log_info(ctx->logger, "## Query %d: Finalizada exitosamente", ctx->query_id);

    // Marcamos la query como finalizada
    ctx->finalizada = true;
    
    // Notificamos al Master que la query finalizó
    send_valor_numerico(ctx->logger, ctx->fd_master, END, ctx->query_id);
    
    

    return true;
}

// ==================== COMUNICACIÓN CON MÓDULO MASTER ====================

void enviar_lectura_master(int fd_master, uint32_t query_id, char* file, char* tag, void* contenido, uint32_t tamanio, t_log* logger) {
    
    // Calcular tamaño correcto del buffer
    uint32_t buffer_size = sizeof(uint32_t) +                   // query_id
                          sizeof(uint32_t) + strlen(file) + 1 +  // file (length + string)
                          sizeof(uint32_t) + strlen(tag) + 1 +   // tag (length + string)
                          sizeof(uint32_t) +                     // tamaño del contenido
                          tamanio;                               // contenido en bytes
    
    
    int offset = 0;
    t_buffer* buffer = buffer_create(buffer_size);
    
    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_string(buffer, &offset, file);
    buffer_add_string(buffer, &offset, tag);
    buffer_add_uint32(buffer, &offset, tamanio);
    
    // Agregamos el contenido leído
    buffer->stream = realloc(buffer->stream, offset + tamanio);
    memcpy(buffer->stream + offset, contenido, tamanio);
    offset += tamanio;
    buffer->size = offset;
    
    t_paquete* paquete = crear_paquete(READ_RESPONSE, buffer);
    enviar_paquete(logger, paquete, fd_master);
    eliminar_paquete(paquete);
    
    log_trace(logger, "Lectura enviada al Master para Query %d", query_id);
}

const char* storage_error_to_string(op_code_t error_code){

    switch (error_code) {
        case FILE_NO_ENCONTRADO:
            return "File/Tag inexistente";
        case FILE_EXISTENTE:
            return "File/Tag ya existe";
        case ESPACIO_INSUFICIENTE:
            return "Espacio insuficiente en Storage";
        case ESCRITURA_NO_PERMITIDA:
            return "Escritura no permitida (File:Tag COMMITED)";
        case LIMITE_EXCEDIDO:
            return "Lectura/escritura fuera de límite del File:Tag";
        default:
            return "Error desconocido del Storage";
    }

}
