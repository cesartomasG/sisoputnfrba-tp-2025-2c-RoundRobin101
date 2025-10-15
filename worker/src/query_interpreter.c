#include "query_interpreter.h"


// ==================== PARSEO DE INSTRUCCIONES ====================

t_tipo_instruccion identificar_tipo_instruccion(const char* str) {
    if (strcmp(str, "CREATE") == 0) return CREATE;
    if (strcmp(str, "TRUNCATE") == 0) return TRUNCATE;
    if (strcmp(str, "WRITE") == 0) return WRITE;
    if (strcmp(str, "READ") == 0) return READ;
    if (strcmp(str, "TAG") == 0) return TAG;
    if (strcmp(str, "COMMIT") == 0) return COMMIT;
    if (strcmp(str, "FLUSH") == 0) return FLUSH;
    if (strcmp(str, "DELETE") == 0) return DELETE;
    if (strcmp(str, "END\n") == 0) return END;
    return INVALID;
}

const char* tipo_instruccion_to_string(t_tipo_instruccion tipo) {
    switch(tipo) {
        case CREATE:    return "CREATE";
        case TRUNCATE:  return "TRUNCATE";
        case WRITE:     return "WRITE";
        case READ:      return "READ";
        case TAG:       return "TAG";
        case COMMIT:    return "COMMIT";
        case FLUSH:     return "FLUSH";
        case DELETE:    return "DELETE";
        case END:       return "END";
        default:        return "INVALID";
    }
}

t_instruccion* parsear_instruccion(char* linea) {
    if (linea == NULL || strlen(linea) == 0) return NULL;
    
    // Eliminar espacios y saltos de línea
    string_trim(&linea);
    if (strlen(linea) == 0) return NULL;
    
    t_instruccion* inst = malloc(sizeof(t_instruccion));
    memset(inst, 0, sizeof(t_instruccion));
    
    char** tokens = string_split(linea, " ");
    if (tokens[0] == NULL) {
        free(inst);
        return NULL;
    }
    
    inst->tipo = identificar_tipo_instruccion(tokens[0]);
    
    switch (inst->tipo) {
        case CREATE: {
            // CREATE <NOMBRE_FILE>:<TAG>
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
        
        case COMMIT:
        case FLUSH:
        case DELETE: {
            // COMMIT/FLUSH/DELETE <NOMBRE_FILE>:<TAG>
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
    buffer_add_uint32(buffer, &offset, inst->tipo);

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

    tamanio += sizeof(uint32_t); // query_id
    tamanio += sizeof(uint32_t); // tipo instruccion
    
    switch(inst->tipo) {
        case CREATE:
        case COMMIT:
        case FLUSH:
        case DELETE:
            // <NOMBRE_FILE>:<TAG>
            tamanio += sizeof(uint32_t) * 2 + strlen(inst->file_origen) + strlen(inst->tag_origen) + 2;
        case TRUNCATE:
            // <NOMBRE_FILE>:<TAG> <TAMAÑO>
            tamanio += sizeof(uint32_t) * 3 + strlen(inst->file_origen) + strlen(inst->tag_origen) + 2;
        case WRITE:
            // <NOMBRE_FILE>:<TAG> <DIRECCION_BASE> <CONTENIDO>
            tamanio += sizeof(u_int32_t) * 4 + strlen(inst->file_origen) + strlen(inst->tag_origen) + strlen(inst->contenido) + 3;
        case READ:
            // <NOMBRE_FILE>:<TAG> <DIRECCION_BASE> <TAMAÑO>
            tamanio += sizeof(uint32_t) * 4 + strlen(inst->file_origen) + strlen(inst->tag_origen) + 2;
        case TAG:
            // <FILE_ORIGEN>:<TAG_ORIGEN> <FILE_DESTINO>:<TAG_DESTINO>
            tamanio += sizeof(uint32_t) * 4 + strlen(inst->file_origen) + strlen(inst->tag_origen) + strlen(inst->file_destino) + strlen(inst->tag_destino) + 4;
        case END:
            // SIN PARAMETROS
        default:
            return sizeof(uint32_t); // caso por defecto
    }
}

// ==================== ENVIO DE INSTRUCCIONES ====================

void enviar_instruccion_storage(t_log* logger, t_instruccion inst, uint32_t query_id, int conexion_storage) {
    
    // Serializamos la instrucción
    t_buffer* buffer = serializar_instruccion(inst);
    
    // Creamos el paquete con el tipo de operación correspondiente y lo enviamos a Storage
    t_paquete* paquete = crear_paquete(inst->tipo, buffer);
    enviar_paquete(logger, paquete, conexion_storage);
    eliminar_paquete(paquete);

    // Recibimos respuesta del Storage
    t_paquete* resp = recibir_paquete(logger, conexion_storage);
    if (!resp) {
        log_error(logger, "## Query %d: No se recibió respuesta del Storage", query_id);
        return;
    }

    if (resp->codigo_operacion == OPERATION_OK)
        log_info(logger, "## Query %d: Instrucción realizada correctamente (%s)", query_id, tipo_instruccion_to_string(inst->tipo));
    else
        log_warning(logger, "## Query %d: Respuesta inesperada (op_code_t = %d)", query_id, resp->codigo_operacion);

    eliminar_paquete(resp);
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

t_contexto_query* query_crear_contexto(uint32_t query_id, char* path_query, uint32_t pc, t_log* logger, t_memoria_interna* memoria, int fd_master, int fd_storage) {
    
    t_contexto_query* contexto = malloc(sizeof(t_contexto_query));
    
    contexto->query_id = query_id;
    contexto->path_query = strdup(path_query);
    contexto->pc = pc;
    contexto->instrucciones = list_create();
    contexto->finalizada = false;
    contexto->desalojada = false;
    contexto->logger = logger;
    contexto->memoria = memoria;
    contexto->fd_master = fd_master;
    contexto->fd_storage = fd_storage;
    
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
        
        // Log de FETCH
        log_info(contexto->logger, "## Query %d: FETCH - Program Counter: %d - %s", contexto->query_id, contexto->pc, tipo_instruccion_to_string(inst->tipo));
        
        // Ejecutar instrucción según su tipo
        switch (inst->tipo) {
            case CREATE:
                ejecutar_create(contexto, inst);
                break;
            case TRUNCATE:
                ejecutar_truncate(contexto, inst);
                break;
            case WRITE:
                ejecutar_write(contexto, inst);
                break;
            case READ:
                ejecutar_read(contexto, inst);
                break;
            case TAG:
                ejecutar_tag(contexto, inst);
                break;
            case COMMIT:
                ejecutar_commit(contexto, inst);
                break;
            case FLUSH:
                ejecutar_flush(contexto, inst);
                break;
            case DELETE:
                ejecutar_delete(contexto, inst);
                break;
            case END:
                ejecutar_end(contexto, inst);
                break;
            default:
                log_error(contexto->logger, "Query %d: Instrucción inválida en PC = %d", contexto->query_id, contexto->pc);
                contexto->finalizada = true;
                break;
        }
        
        if (!contexto->finalizada && !contexto->desalojada) {
            // Log de instrucción realizada
            log_info(contexto->logger, "## Query %d: - Instrucción realizada: %s", contexto->query_id, tipo_instruccion_to_string(inst->tipo));
            contexto->pc++;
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
            // Creamos una instrucción FLUSH temporal
            t_instruccion flush_inst;
            flush_inst.tipo = INST_FLUSH;
            flush_inst.file_origen = tabla->file_tag->nombre_file;
            flush_inst.tag_origen = tabla->file_tag->tag;
            flush_inst.file_destino = NULL;
            flush_inst.tag_destino = NULL;
            flush_inst.contenido = NULL;
            
            ejecutar_flush(contexto, &flush_inst);
        }
    }

    log_info(contexto->logger, "## Query %d: Desalojada por pedido del Master", contexto->query_id);
    return contexto->pc;
}

// ==================== EJECUCIÓN DE INSTRUCCIONES ====================

void ejecutar_create(t_contexto_query* ctx, t_instruccion* inst) {
    enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
}

void ejecutar_truncate(t_contexto_query* ctx, t_instruccion* inst) {
    enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
}

void ejecutar_write(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Crear File:Tag
    t_file_tag* file_tag = file_tag_crear(inst->file_origen, inst->tag_origen);
    
    // Escribir en memoria interna
    uint32_t tamanio = strlen(inst->contenido);
    memoria_escribir(ctx->memoria, file_tag, inst->direccion_base, 
                     inst->contenido, tamanio, ctx->query_id);
    
    file_tag_destruir(file_tag);
}

void ejecutar_read(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Crear File:Tag
    t_file_tag* file_tag = file_tag_crear(inst->file_origen, inst->tag_origen);
    
    // Leer de memoria interna
    void* contenido = memoria_leer(ctx->memoria, file_tag, 
                                   inst->direccion_base, inst->tamanio,
                                   ctx->query_id);
    
    // Enviar contenido leído al Master
    master_enviar_lectura(ctx->fd_master, ctx->query_id, 
                         inst->file_origen, inst->tag_origen,
                         contenido, inst->tamanio, ctx->logger);
    
    free(contenido);
    file_tag_destruir(file_tag);
}

void ejecutar_tag(t_contexto_query* ctx, t_instruccion* inst) {
    enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
}

void ejecutar_commit(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Primero ejecutar FLUSH implícito (según consigna)
    ejecutar_flush(ctx, inst);
    
    // Luego enviar COMMIT al storage
    enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
}

void ejecutar_flush(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Obtener tabla de páginas del File:Tag
    t_file_tag* file_tag = file_tag_crear(inst->file_origen, inst->tag_origen);
    t_tabla_paginas* tabla = memoria_obtener_tabla(ctx->memoria, file_tag);
    
    if (tabla != NULL) {
        // Recorrer todas las páginas modificadas y escribirlas en storage
        for (int i = 0; i < list_size(tabla->paginas); i++) {
            t_pagina* pagina = list_get(tabla->paginas, i);
            
            if (pagina->presente && pagina->modificada) {
                // Obtener contenido de la página desde memoria
                uint32_t numero_marco = pagina->numero_marco;
                void* contenido = ctx->memoria->marcos[numero_marco]->contenido;
                
                // Crear instrucción WRITE temporal para enviar el bloque
                t_instruccion write_inst;
                write_inst.tipo = INST_WRITE;
                write_inst.file_origen = inst->file_origen;
                write_inst.tag_origen = inst->tag_origen;
                write_inst.direccion_base = pagina->numero_pagina; // El número de bloque lógico
                write_inst.tamanio = ctx->memoria->tam_pagina;
                write_inst.contenido = contenido; // Apuntamos directamente al contenido
                write_inst.file_destino = NULL;
                write_inst.tag_destino = NULL;
                
                // Enviar bloque al storage usando WRITE
                enviar_instruccion_storage(ctx->logger, &write_inst, ctx->query_id, ctx->fd_storage);
                
                // Marcar página como no modificada
                pagina->modificada = false;
                pagina->modificacion = 0;
            }
        }
    }
    
    file_tag_destruir(file_tag);
}

void ejecutar_delete(t_contexto_query* ctx, t_instruccion* inst) {
    
    // Liberar marcos de memoria asociados al File:Tag
    t_file_tag* file_tag = file_tag_crear(inst->file_origen, inst->tag_origen);
    memoria_liberar_marcos_file_tag(ctx->memoria, file_tag, ctx->query_id);
    file_tag_destruir(file_tag);
    
    // Enviar DELETE al storage
    enviar_instruccion_storage(ctx->logger, inst, ctx->query_id, ctx->fd_storage);
}

void ejecutar_end(t_contexto_query* ctx, t_instruccion* inst) {
    log_trace(ctx->logger, "Query %d: Ejecutando END", ctx->query_id);
    
    // Marcamos la query como finalizada
    ctx->finalizada = true;
    
    // Notificamos al Master que la query finalizó
    send_valor_numerico(ctx->logger, ctx->fd_master, END, ctx->query_id);
    
    log_info(ctx->logger, "## Query %d: Finalizada exitosamente", ctx->query_id);
}

// ==================== COMUNICACIÓN CON MÓDULO MASTER ====================

void master_enviar_lectura(int fd_master, uint32_t query_id, char* file, char* tag, void* contenido, uint32_t tamanio, t_log* logger) {
    
    int offset = 0;
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 2 + strlen(file) + strlen(tag) + 2 + tamanio);
    
    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_string(buffer, &offset, file);
    buffer_add_string(buffer, &offset, tag);
    buffer_add_uint32(buffer, &offset, tamanio);
    
    // Agregar contenido leído
    buffer->stream = realloc(buffer->stream, offset + tamanio);
    memcpy(buffer->stream + offset, contenido, tamanio);
    offset += tamanio;
    buffer->size = offset;
    
    t_paquete* paquete = crear_paquete(READ_RESPONSE, buffer);
    enviar_paquete(logger, paquete, fd_master);
    eliminar_paquete(paquete);
    
    log_trace(logger, "Lectura enviada al Master para Query %d", query_id);
}