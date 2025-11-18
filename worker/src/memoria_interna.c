#include "memoria_interna.h"

// ===================== CREACION Y DESTRUCCION DE MEMORIA ====================

t_memoria_interna* memoria_crear(uint32_t tam_memoria, uint32_t tam_pagina, uint32_t retardo_memoria, t_algoritmo_reemplazo algoritmo_reemplazo, t_log* logger) {
    
    t_memoria_interna* memoria = malloc(sizeof(t_memoria_interna));
    
    memoria->tam_memoria = tam_memoria;
    memoria->tam_pagina = tam_pagina;
    memoria->cantidad_marcos = tam_memoria / tam_pagina;
    memoria->retardo_memoria = retardo_memoria;
    memoria->algoritmo_reemplazo = algoritmo_reemplazo;
    memoria->logger = logger;

    // Asignar espacio de usuario
    memoria->espacio_usuario = malloc(tam_memoria);
    memset(memoria->espacio_usuario, 0, tam_memoria);
    
    // Inicializar marcos
    memoria->marcos = malloc(sizeof(t_marco*) * memoria->cantidad_marcos);
    for (uint32_t i = 0; i < memoria->cantidad_marcos; i++) {
        memoria->marcos[i] = malloc(sizeof(t_marco));
        memoria->marcos[i]->numero_marco = i;
        memoria->marcos[i]->ocupado = false;
        memoria->marcos[i]->file_tag = NULL;
        memoria->marcos[i]->numero_pagina = 0;
        memoria->marcos[i]->contenido = memoria->espacio_usuario + (i * tam_pagina);
    }
    
    memoria->tablas_paginas = list_create();
    memoria->clock_puntero = 0;
    memoria->contador_acceso = 0;
    
    pthread_mutex_init(&memoria->mutex_memoria, NULL);
    
    log_info(logger, "Memoria Interna creada: %d bytes, %d marcos de %d bytes, algoritmo %s", tam_memoria, memoria->cantidad_marcos, tam_pagina, algoritmo_reemplazo);
    
    return memoria;
}

void memoria_destruir(t_memoria_interna* memoria) {
    
    if (memoria == NULL) return;
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    // Liberar tablas de páginas
    for (int i = 0; i < list_size(memoria->tablas_paginas); i++) {
        t_tabla_paginas* tabla = list_get(memoria->tablas_paginas, i);
        list_destroy_and_destroy_elements(tabla->paginas, (void*)free);
        file_tag_destruir(tabla->file_tag);
        free(tabla);
    }
    list_destroy(memoria->tablas_paginas);
    
    // Liberar marcos
    for (uint32_t i = 0; i < memoria->cantidad_marcos; i++) {
        free(memoria->marcos[i]);
    }
    free(memoria->marcos);
    
    free(memoria->espacio_usuario);
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
    pthread_mutex_destroy(&memoria->mutex_memoria);
    
    free(memoria);
}

// ===================== ESCRIBIR EN Y LEER DE MEMORIA ====================

void memoria_escribir(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, void* contenido, uint32_t tamanio, uint32_t query_id, int fd_storage) {
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    uint32_t bytes_escritos = 0;
    while (bytes_escritos < tamanio) {
        uint32_t direccion_actual = direccion_base + bytes_escritos;
        uint32_t direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        
        if (direccion_fisica == UINT32_MAX) {
            // Page fault - solicitar bloque al Storage
            uint32_t numero_pagina = direccion_actual / memoria->tam_pagina;
            pthread_mutex_unlock(&memoria->mutex_memoria);

            log_info(memoria->logger, "Query %d: - Memoria Miss - File: %s - Tag: %s - Pagina: %d", query_id, file_tag->nombre_file, file_tag->tag, numero_pagina);
            
            // Solicitar bloque al Storage
            void* contenido_storage = solicitar_bloque_storage(memoria->logger, fd_storage, file_tag, numero_pagina, memoria->tam_pagina, query_id);
            
            if (contenido_storage == NULL) {
                log_error(memoria->logger, "Query %d: Error cargando bloque %d desde Storage", query_id, numero_pagina);
                // Crear bloque vacío como fallback
                contenido_storage = calloc(1, memoria->tam_pagina);
            }
            
            memoria_cargar_pagina(memoria, file_tag, numero_pagina, contenido_storage, query_id, fd_storage);
            free(contenido_storage);
            
            pthread_mutex_lock(&memoria->mutex_memoria);
            direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        }
        
        uint32_t bytes_en_pagina = memoria->tam_pagina - (direccion_actual % memoria->tam_pagina);
        uint32_t bytes_a_escribir = (tamanio - bytes_escritos < bytes_en_pagina) ?  (tamanio - bytes_escritos) : bytes_en_pagina;
        
        // Escribir en memoria
        memcpy(memoria->espacio_usuario + direccion_fisica, contenido + bytes_escritos, bytes_a_escribir);
        
        // Marcar página como modificada
        uint32_t numero_pagina = direccion_actual / memoria->tam_pagina;
        t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, file_tag);
        t_pagina* pagina = memoria_obtener_pagina(tabla, numero_pagina);
        if (pagina != NULL) {
            pagina->modificada = true;
            pagina->modificacion = 1;
        }
        
        memoria_aplicar_retardo(memoria);
        
        log_info(memoria->logger, "Query %d: Acción: ESCRIBIR - Dirección Física: %d - Valor: %.*s", query_id, direccion_fisica, bytes_a_escribir, (char*)(contenido + bytes_escritos));
        
        bytes_escritos += bytes_a_escribir;
    }
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
}

void* memoria_leer(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, uint32_t tamanio, uint32_t query_id, int fd_storage) {
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    void* buffer = malloc(tamanio);
    uint32_t bytes_leidos = 0;
    
    while (bytes_leidos < tamanio) {
        uint32_t direccion_actual = direccion_base + bytes_leidos;
        uint32_t direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        
        if (direccion_fisica == UINT32_MAX) {
            // Page fault - solicitar bloque al Storage
            uint32_t numero_pagina = direccion_actual / memoria->tam_pagina;
            pthread_mutex_unlock(&memoria->mutex_memoria);
            
            log_info(memoria->logger, "Query %d: - Memoria Miss - File: %s - Tag: %s - Pagina: %d",  query_id, file_tag->nombre_file, file_tag->tag, numero_pagina);
            
            // ✅ Solicitar bloque al Storage
            void* contenido_storage = solicitar_bloque_storage(memoria->logger, fd_storage, file_tag, numero_pagina, memoria->tam_pagina, query_id);
            
            if (contenido_storage == NULL) {
                log_error(memoria->logger, "Query %d: Error cargando bloque %d desde Storage", query_id, numero_pagina);
                // Crear bloque vacío como fallback
                contenido_storage = calloc(1, memoria->tam_pagina);
            }
            
            memoria_cargar_pagina(memoria, file_tag, numero_pagina, contenido_storage, query_id, fd_storage);
            free(contenido_storage);
            
            pthread_mutex_lock(&memoria->mutex_memoria);
            direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        }
        
        uint32_t bytes_en_pagina = memoria->tam_pagina - (direccion_actual % memoria->tam_pagina);
        uint32_t bytes_a_leer = (tamanio - bytes_leidos < bytes_en_pagina) ? (tamanio - bytes_leidos) : bytes_en_pagina;
        
        // Leer de memoria
        memcpy(buffer + bytes_leidos, memoria->espacio_usuario + direccion_fisica, bytes_a_leer);
        
        memoria_aplicar_retardo(memoria);
        
        log_info(memoria->logger, "Query %d: Acción: LEER - Dirección Física: %d - Valor: %.*s", query_id, direccion_fisica, bytes_a_leer, (char*)(buffer + bytes_leidos));
        
        bytes_leidos += bytes_a_leer;
    }
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
    return buffer;
}

// ===================== GESTION DE TABLAS Y PAGINAS ====================

t_tabla_paginas* memoria_obtener_tabla(t_memoria_interna* memoria, t_file_tag* file_tag) {
    
    for (int i = 0; i < list_size(memoria->tablas_paginas); i++) {
        t_tabla_paginas* tabla = list_get(memoria->tablas_paginas, i);
        if (file_tag_comparar(tabla->file_tag, file_tag)) {
            return tabla;
        }
    }
    return NULL;
}

t_tabla_paginas* memoria_crear_tabla(t_memoria_interna* memoria, t_file_tag* file_tag) {
    
    t_tabla_paginas* tabla = malloc(sizeof(t_tabla_paginas));
    tabla->file_tag = crear_file_tag(file_tag->nombre_file, file_tag->tag);
    tabla->paginas = list_create();
    list_add(memoria->tablas_paginas, tabla);
    return tabla;
}

t_pagina* memoria_obtener_pagina(t_tabla_paginas* tabla, uint32_t numero_pagina) {
    
    for (int i = 0; i < list_size(tabla->paginas); i++) {
        t_pagina* pagina = list_get(tabla->paginas, i);
        if (pagina->numero_pagina == numero_pagina) {
            return pagina;
        }
    }
    return NULL;
}

void memoria_cargar_pagina(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t numero_pagina, void* contenido, uint32_t query_id, int fd_storage) {
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, file_tag);
    if (tabla == NULL) {
        tabla = memoria_crear_tabla(memoria, file_tag);
    }
    
    t_pagina* pagina = memoria_obtener_pagina(tabla, numero_pagina);
    if (pagina == NULL) {
        pagina = malloc(sizeof(t_pagina));
        pagina->numero_pagina = numero_pagina;
        pagina->presente = false;
        pagina->modificada = false;
        pagina->ultimo_acceso = 0;
        pagina->referencia = 0;
        pagina->modificacion = 0;
        pagina->file_tag = file_tag_crear(file_tag->nombre_file, file_tag->tag);
        list_add(tabla->paginas, pagina);
    }
    
    // Buscar marco libre o reemplazar
    t_marco* marco = memoria_obtener_marco_libre(memoria);
    uint32_t numero_marco;
    
    if (marco == NULL) {
        // No hay marcos libres, ejecutar algoritmo de reemplazo
        if (memoria->algoritmo_reemplazo == LRU) {
            numero_marco = memoria_reemplazar_lru(memoria, query_id);
        } else { // CLOCK-M
            numero_marco = memoria_reemplazar_clock_m(memoria, query_id);
        }
        marco = memoria->marcos[numero_marco];
    } else {
        numero_marco = marco->numero_marco;
    }
    
    // Asignar marco a la página
    pagina->numero_marco = numero_marco;
    pagina->presente = true;
    pagina->ultimo_acceso = ++memoria->contador_acceso;
    pagina->referencia = 1;
    
    marco->ocupado = true;
    marco->file_tag = file_tag_crear(file_tag->nombre_file, file_tag->tag);
    marco->numero_pagina = numero_pagina;
    
    // Copiar contenido
    memcpy(marco->contenido, contenido, memoria->tam_pagina);
    
    log_info(memoria->logger, "Query %d: Se asigna el Marco: %d a la Página: %d perteneciente al - File: %s - Tag: %s",
             query_id, numero_marco, numero_pagina, file_tag->nombre_file, file_tag->tag);
    log_info(memoria->logger, "Query %d: - Memoria Add - File: %s - Tag: %s - Pagina: %d - Marco: %d",
             query_id, file_tag->nombre_file, file_tag->tag, numero_pagina, numero_marco);
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
}

uint32_t memoria_traducir_direccion(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_logica, uint32_t query_id) {
    
    uint32_t numero_pagina = direccion_logica / memoria->tam_pagina;
    uint32_t desplazamiento = direccion_logica % memoria->tam_pagina;
    
    t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, file_tag);
    if (tabla == NULL) {
        log_error(memoria->logger, "Query %d: Tabla de páginas no encontrada para %s:%s", query_id, file_tag->nombre_file, file_tag->tag);
        return 0;
    }
    
    t_pagina* pagina = memoria_obtener_pagina(tabla, numero_pagina);
    if (pagina == NULL || !pagina->presente) {
        log_info(memoria->logger, "Query %d: - Memoria Miss - File: %s - Tag: %s - Pagina: %d", query_id, file_tag->nombre_file, file_tag->tag, numero_pagina);
        return UINT32_MAX; // Indica page fault
    }
    
    // Actualizar información de acceso
    pagina->ultimo_acceso = ++memoria->contador_acceso;
    pagina->referencia = 1;
    
    uint32_t direccion_fisica = pagina->numero_marco * memoria->tam_pagina + desplazamiento;
    return direccion_fisica;
}

// ===================== FUNCIONES DE FILE:TAG ====================

t_file_tag* file_tag_crear(char* nombre_file, char* tag){

    t_file_tag* ft = malloc(sizeof(t_file_tag));
    ft->nombre_file = strdup(nombre_file);
    ft->tag = strdup(tag);
    return ft;

}

void file_tag_destruir(t_file_tag* file_tag){

    if(file_tag == NULL) return;
    free(file_tag->nombre_file);
    free(file_tag->tag);
    free(file_tag);

}

bool file_tag_comparar(t_file_tag* ft1, t_file_tag* ft2) {
    
    if (ft1 == NULL || ft2 == NULL) return false;
    return strcmp(ft1->nombre_file, ft2->nombre_file) == 0 && strcmp(ft1->tag, ft2->tag) == 0;
}

char* file_tag_to_string(t_file_tag* file_tag) {
    char* resultado = malloc(strlen(file_tag->nombre_file) + strlen(file_tag->tag) + 2);
    sprintf(resultado, "%s:%s", file_tag->nombre_file, file_tag->tag);
    return resultado;
}

// ===================== ALGORITMOS DE REEMPLAZO ====================

uint32_t memoria_reemplazar_lru(t_memoria_interna* memoria, uint32_t query_id) {
    
    uint32_t marco_victima = 0;
    uint32_t menor_acceso = UINT32_MAX;
    
    // Buscar el marco con el menor último acceso
    for (uint32_t i = 0; i < memoria->cantidad_marcos; i++) {
        if (memoria->marcos[i]->ocupado) {
            t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, memoria->marcos[i]->file_tag);
            if (tabla != NULL) {
                t_pagina* pagina = memoria_obtener_pagina(tabla, memoria->marcos[i]->numero_pagina);
                if (pagina != NULL && pagina->ultimo_acceso < menor_acceso) {
                    menor_acceso = pagina->ultimo_acceso;
                    marco_victima = i;
                }
            }
        }
    }
    
    t_marco* marco = memoria->marcos[marco_victima];
    t_tabla_paginas* tabla_victima = memoria_obtener_tabla(memoria, marco->file_tag);
    t_pagina* pagina_victima = memoria_obtener_pagina(tabla_victima, marco->numero_pagina);
    
    log_info(memoria->logger, "## Query %d: Se reemplaza la página %s:%s/%d (LRU)", query_id, marco->file_tag->nombre_file, marco->file_tag->tag, marco->numero_pagina);
    
    // Si está modificada, debería escribirse en storage antes de liberar
    if (pagina_victima != NULL && pagina_victima->modificada) {
        log_trace(memoria->logger, "Query %d: Página modificada, debería escribirse en Storage", query_id);
    }
    
    // Liberar marco
    pagina_victima->presente = false;
    pagina_victima->numero_marco = 0;
    
    log_info(memoria->logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s",
             query_id, marco_victima, marco->file_tag->nombre_file, marco->file_tag->tag);
    
    file_tag_destruir(marco->file_tag);
    marco->file_tag = NULL;
    marco->ocupado = false;
    
    return marco_victima;
}

uint32_t memoria_reemplazar_clock_m(t_memoria_interna* memoria, uint32_t query_id) {
    while (true) {
        t_marco* marco = memoria->marcos[memoria->clock_puntero];
        
        if (marco->ocupado) {
            t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, marco->file_tag);
            if (tabla != NULL) {
                t_pagina* pagina = memoria_obtener_pagina(tabla, marco->numero_pagina);
                
                if (pagina != NULL) {
                    // Algoritmo CLOCK-M: (R=0, M=0) -> reemplazar
                    if (pagina->referencia == 0 && pagina->modificacion == 0) {
                        uint32_t victima = memoria->clock_puntero;
                        memoria->clock_puntero = (memoria->clock_puntero + 1) % memoria->cantidad_marcos;
                        
                        log_info(memoria->logger, "## Query %d: Se reemplaza la página %s:%s/%d (CLOCK-M)",
                                 query_id, marco->file_tag->nombre_file, marco->file_tag->tag, marco->numero_pagina);
                        
                        pagina->presente = false;
                        pagina->numero_marco = 0;
                        
                        log_info(memoria->logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s",
                                 query_id, victima, marco->file_tag->nombre_file, marco->file_tag->tag);
                        
                        file_tag_destruir(marco->file_tag);
                        marco->file_tag = NULL;
                        marco->ocupado = false;
                        
                        return victima;
                    }
                    
                    // Si R=1, poner R=0 y continuar
                    if (pagina->referencia == 1) {
                        pagina->referencia = 0;
                    }
                }
            }
        }
        
        memoria->clock_puntero = (memoria->clock_puntero + 1) % memoria->cantidad_marcos;
    }
}

// ===================== AUXILIARES ====================

void memoria_liberar_marcos_file_tag(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t query_id) {
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    for (uint32_t i = 0; i < memoria->cantidad_marcos; i++) {
        t_marco* marco = memoria->marcos[i];
        if (marco->ocupado && marco->file_tag != NULL && 
            file_tag_comparar(marco->file_tag, file_tag)) {
            
            log_info(memoria->logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s",
                     query_id, i, file_tag->nombre_file, file_tag->tag);
            
            file_tag_destruir(marco->file_tag);
            marco->file_tag = NULL;
            marco->ocupado = false;
        }
    }
    
    // Remover tabla de páginas
    for (int i = 0; i < list_size(memoria->tablas_paginas); i++) {
        t_tabla_paginas* tabla = list_get(memoria->tablas_paginas, i);
        if (file_tag_comparar(tabla->file_tag, file_tag)) {
            list_remove(memoria->tablas_paginas, i);
            list_destroy_and_destroy_elements(tabla->paginas, (void*)free);
            file_tag_destruir(tabla->file_tag);
            free(tabla);
            break;
        }
    }
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
}

t_marco* memoria_obtener_marco_libre(t_memoria_interna* memoria) {
    for (uint32_t i = 0; i < memoria->cantidad_marcos; i++) {
        if (!memoria->marcos[i]->ocupado) {
            return memoria->marcos[i];
        }
    }
    return NULL;
}

void memoria_aplicar_retardo(t_memoria_interna* memoria) {
    usleep(memoria->retardo_memoria * 1000);
}

void* solicitar_bloque_storage(t_log* logger, int fd_storage, t_file_tag* file_tag, uint32_t numero_pagina, uint32_t tam_pagina, uint32_t query_id) {
    
    log_info(logger, "Query %d: Solicitando bloque %d de %s:%s al Storage", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag);
    
    // Calcular tamaño del buffer
    uint32_t buffer_size = sizeof(uint32_t) * 4 + sizeof(uint32_t) + strlen(file_tag->nombre_file) + 1 + sizeof(uint32_t) + strlen(file_tag->tag) + 1; // query_id, tipo, num_pag, tamanio
    
    t_buffer* buffer = buffer_create(buffer_size);
    int offset = 0;
    
    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_uint32(buffer, &offset, READ);
    buffer_add_string(buffer, &offset, file_tag->nombre_file);
    buffer_add_string(buffer, &offset, file_tag->tag);
    buffer_add_uint32(buffer, &offset, numero_pagina);  // Número de bloque lógico
    buffer_add_uint32(buffer, &offset, tam_pagina);     // Tamaño completo del bloque
    
    t_paquete* paquete = crear_paquete(READ, buffer);
    enviar_paquete(logger, paquete, fd_storage);
    eliminar_paquete(paquete);
    
    // Recibir READ_RESPONSE del Storage
    t_paquete* respuesta = recibir_paquete(logger, fd_storage);
    if (respuesta == NULL) {
        log_error(logger, "Query %d: Storage no respondió al solicitar bloque %d de %s:%s", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag);
        return NULL;
    }
    
    if (respuesta->codigo_operacion != READ_RESPONSE) {
        log_error(logger, "Query %d: Storage devolvió error (op_code=%d) al leer bloque %d de %s:%s", query_id, respuesta->codigo_operacion, numero_pagina, file_tag->nombre_file, file_tag->tag);
        eliminar_paquete(respuesta);
        return NULL;
    }
    
    // Deserializar respuesta: query_id, file, tag, tamanio, contenido
    int resp_offset = 0;
    uint32_t resp_query_id = buffer_read_uint32(respuesta->buffer, &resp_offset);
    char* resp_file = buffer_read_string(respuesta->buffer, &resp_offset);
    char* resp_tag = buffer_read_string(respuesta->buffer, &resp_offset);
    uint32_t resp_tamanio = buffer_read_uint32(respuesta->buffer, &resp_offset);
    
    // Copiar contenido binario
    void* contenido = malloc(resp_tamanio);
    memcpy(contenido, respuesta->buffer->stream + resp_offset, resp_tamanio);
    
    log_info(logger, "Query %d: Bloque %d de %s:%s recibido desde Storage (%u bytes)", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag, resp_tamanio);
    
    free(resp_file);
    free(resp_tag);
    eliminar_paquete(respuesta);
    
    return contenido;
}