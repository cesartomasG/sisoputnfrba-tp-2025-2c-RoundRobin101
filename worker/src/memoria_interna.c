#include "memoria_interna.h"
#include <utils/conexiones.h>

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
    
    log_info(logger, "Memoria Interna creada: %d bytes, %d marcos de %d bytes, algoritmo %s", tam_memoria, memoria->cantidad_marcos, tam_pagina, algoritmo_to_string(algoritmo_reemplazo));
    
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

bool memoria_escribir(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, void* contenido, uint32_t tamanio, uint32_t query_id, int fd_storage) {
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    uint32_t bytes_escritos = 0;
    while (bytes_escritos < tamanio) {
        uint32_t direccion_actual = direccion_base + bytes_escritos;
        uint32_t direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        
        if (direccion_fisica == UINT32_MAX) {
            // Page fault - solicitar bloque al Storage
            uint32_t numero_pagina = direccion_actual / memoria->tam_pagina;
            pthread_mutex_unlock(&memoria->mutex_memoria);

            // LOG OBLIGATORIO - BLOQUE FALTANTE EN MEMORIA
            log_info(memoria->logger, "Query %d: - Memoria Miss - File: %s - Tag: %s - Pagina: %d", query_id, file_tag->nombre_file, file_tag->tag, numero_pagina);
            
            // Solicitar bloque al Storage
            op_code_t error_code;
            void* contenido_storage = solicitar_bloque_storage(memoria->logger, fd_storage, file_tag, numero_pagina, memoria->tam_pagina, query_id, &error_code);
            
            if (contenido_storage == NULL) {
                // Verificar tipo de error
                if (error_code == LIMITE_EXCEDIDO) {
                    log_error(memoria->logger, "Query %d: ERROR - Escritura fuera de límite en %s:%s (dirección %u)", query_id, file_tag->nombre_file, file_tag->tag, direccion_base);
                } else {
                    log_error(memoria->logger, "Query %d: Error cargando bloque %d desde Storage", query_id, numero_pagina);
                }
                return false;
            }

            memoria_cargar_pagina(memoria, file_tag, numero_pagina, contenido_storage, query_id, fd_storage);
            free(contenido_storage);
            
            pthread_mutex_lock(&memoria->mutex_memoria);
            direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        }

        if (direccion_fisica == UINT32_MAX) {
            pthread_mutex_unlock(&memoria->mutex_memoria);
            log_error(memoria->logger, "Query %d: Error: no se pudo mapear la dirección lógica %u después de cargar la página. Posible fallo en reemplazo de página con escritura pendiente", query_id, direccion_actual);
            return false;
        }
        
        uint32_t bytes_en_pagina = memoria->tam_pagina - (direccion_actual % memoria->tam_pagina);
        uint32_t bytes_a_escribir = (tamanio - bytes_escritos < bytes_en_pagina) ?  (tamanio - bytes_escritos) : bytes_en_pagina;

        // Validar no escribir más allá de tam_pagina
        if (bytes_a_escribir > memoria->tam_pagina) {
            log_error(memoria->logger, "## Query %d - ERROR: bytes_a_escribir (%u) > tam_pagina (%u)", 
                      query_id, bytes_a_escribir, memoria->tam_pagina);
            pthread_mutex_unlock(&memoria->mutex_memoria);
            return false;
        }
        
        // Escribir en memoria
        memcpy((uint8_t*)memoria->espacio_usuario + direccion_fisica, (uint8_t*)contenido + bytes_escritos, bytes_a_escribir);
        //memcpy(memoria->espacio_usuario + direccion_fisica, contenido + bytes_escritos, bytes_a_escribir);
        
        // Marcar página como modificada
        uint32_t numero_pagina = direccion_actual / memoria->tam_pagina;
        t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, file_tag);
        t_pagina* pagina = memoria_obtener_pagina(tabla, numero_pagina);
        if (pagina != NULL) {
            pagina->modificada = true;
            pagina->modificacion = 1;
        }
        
        memoria_aplicar_retardo(memoria);
        
        // LOG OBLIGATORIO - ESCRITURA MEMORIA
        log_info(memoria->logger, "Query %d: Acción: ESCRIBIR - Dirección Física: %d - Valor: %.*s", query_id, direccion_fisica, bytes_a_escribir, (char*)(contenido + bytes_escritos));
        
        bytes_escritos += bytes_a_escribir;
    }
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
    return true;
}

void* memoria_leer(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, uint32_t tamanio, uint32_t query_id, int fd_storage) {
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    void* buffer = malloc(tamanio);

    if (buffer == NULL) {
        pthread_mutex_unlock(&memoria->mutex_memoria);
        log_error(memoria->logger, "Query %d: Error al asignar buffer de lectura", query_id);
        return NULL;
    }

    uint32_t bytes_leidos = 0;
    
    while (bytes_leidos < tamanio) {
        uint32_t direccion_actual = direccion_base + bytes_leidos;
        uint32_t direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        
        if (direccion_fisica == UINT32_MAX) {
            // Page fault - solicitar bloque al Storage
            uint32_t numero_pagina = direccion_actual / memoria->tam_pagina;
            pthread_mutex_unlock(&memoria->mutex_memoria);
            
            // LOG OBLIGATORIO - BLOQUE FALTANTE EN MEMORIA
            log_info(memoria->logger, "Query %d: - Memoria Miss - File: %s - Tag: %s - Pagina: %d",  query_id, file_tag->nombre_file, file_tag->tag, numero_pagina);
            
            // Solicitar bloque al Storage
            op_code_t error_code;
            void* contenido_storage = solicitar_bloque_storage(memoria->logger, fd_storage, file_tag, numero_pagina, memoria->tam_pagina, query_id, &error_code);
            
            if (contenido_storage == NULL) {
                // Verificar tipo de error
                if (error_code == LIMITE_EXCEDIDO) {
                    log_error(memoria->logger, "Query %d: ERROR - Lectura fuera de límite en %s:%s (dirección %u)", query_id, file_tag->nombre_file, file_tag->tag, direccion_base);
                } else {
                    log_error(memoria->logger, "Query %d: ERROR - No se pudo cargar bloque %d desde Storage", query_id, numero_pagina);
                }
                free(buffer);
                return NULL;
            }
            
            memoria_cargar_pagina(memoria, file_tag, numero_pagina, contenido_storage, query_id, fd_storage);
            free(contenido_storage);
            
            pthread_mutex_lock(&memoria->mutex_memoria);
            direccion_fisica = memoria_traducir_direccion(memoria, file_tag, direccion_actual, query_id);
        }

        if (direccion_fisica == UINT32_MAX) {
            pthread_mutex_unlock(&memoria->mutex_memoria);
            log_error(memoria->logger, "Query %d: Error: no se pudo mapear la dirección lógica %u después de cargar la página.", query_id, direccion_actual);
            free(buffer);
            return NULL;
        }
        
        uint32_t bytes_en_pagina = memoria->tam_pagina - (direccion_actual % memoria->tam_pagina);
        uint32_t bytes_a_leer = (tamanio - bytes_leidos < bytes_en_pagina) ? (tamanio - bytes_leidos) : bytes_en_pagina;
        
        // Leer de memoria
        memcpy(buffer + bytes_leidos, memoria->espacio_usuario + direccion_fisica, bytes_a_leer);
        
        memoria_aplicar_retardo(memoria);
        
        // LOG OBLIGATORIO - LECTURA DE MEMORIA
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
    tabla->file_tag = file_tag_crear(file_tag->nombre_file, file_tag->tag);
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
        list_add(tabla->paginas, pagina);
    }
    
    // Buscar marco libre o reemplazar
    t_marco* marco = memoria_obtener_marco_libre(memoria);
    uint32_t numero_marco;
    
    if (marco == NULL) {
        // No hay marcos libres, ejecutar algoritmo de reemplazo
        if (memoria->algoritmo_reemplazo == LRU) {
            numero_marco = memoria_reemplazar_lru(memoria, query_id, fd_storage);
        } else { // CLOCK-M
            numero_marco = memoria_reemplazar_clock_m(memoria, query_id, fd_storage);
        }

        if (numero_marco == UINT32_MAX) {
            log_error(memoria->logger, "Query %d: ERROR - No se pudo realizar reemplazo de página. No es posible cargar bloque %d de %s:%s", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag);
            pthread_mutex_unlock(&memoria->mutex_memoria);
            // El caller deberá detectar que la página no se cargó
            // (verificando que presente = false)
            return;
        }

        marco = memoria->marcos[numero_marco];
    } else {
        numero_marco = marco->numero_marco;
    }

    // LOG OBLIGATORIO - ASIGNACIÓN DE MARCO
    log_info(memoria->logger, "Query %d: Se asigna el Marco: %d a la Página: %d perteneciente al - File: %s - Tag: %s", query_id, numero_marco, numero_pagina, file_tag->nombre_file, file_tag->tag);
    
    // Asignar marco a la página
    pagina->numero_marco = numero_marco;
    pagina->presente = true;
    pagina->ultimo_acceso = ++memoria->contador_acceso;
    pagina->referencia = 1;
    
    marco->ocupado = true;
    marco->file_tag = tabla->file_tag; 
    marco->numero_pagina = numero_pagina;
    
    // Copiar contenido
    memcpy(marco->contenido, contenido, memoria->tam_pagina);
    
    // LOG OBLIGATORIO - BLOQUE INGRESADO EN MEMORIA
    log_info(memoria->logger, "Query %d: - Memoria Add - File: %s - Tag: %s - Pagina: %d - Marco: %d", query_id, file_tag->nombre_file, file_tag->tag, numero_pagina, numero_marco);
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
}

uint32_t memoria_traducir_direccion(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_logica, uint32_t query_id) {
    
    uint32_t numero_pagina = direccion_logica / memoria->tam_pagina;
    uint32_t desplazamiento = direccion_logica % memoria->tam_pagina;
    
    t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, file_tag);
    if (tabla == NULL) {
        log_error(memoria->logger, "Query %d: Tabla de páginas no encontrada para %s:%s", query_id, file_tag->nombre_file, file_tag->tag);
        return UINT32_MAX;
    }
    
    t_pagina* pagina = memoria_obtener_pagina(tabla, numero_pagina);
    if (pagina == NULL || !pagina->presente) {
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

uint32_t memoria_reemplazar_lru(t_memoria_interna* memoria, uint32_t query_id, int fd_storage) {
    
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
    
    // LOG OBLIGATORIO - REEMPLAZO ALGORITMO
    log_info(memoria->logger, "## Query %d: Se reemplaza la página %s:%s/%d (LRU)", query_id, marco->file_tag->nombre_file, marco->file_tag->tag, marco->numero_pagina);
    
    // Si está modificada, escribimos en Storage antes de liberar
    if (pagina_victima != NULL && pagina_victima->modificada) {
        bool escritura_exitosa = escribir_pagina_modificada_storage(memoria, marco, pagina_victima, query_id, fd_storage, memoria->logger);

        if (!escritura_exitosa) {
            // ERROR: No se pudo escribir la página modificada
            log_error(memoria->logger, "Query %d: ERROR - No se pudo persistir página modificada antes de reemplazo. Se perderían datos. Abortando operación de memoria.", query_id);
            return UINT32_MAX;
        }
    }
    
    // Liberar marco
    pagina_victima->presente = false;
    pagina_victima->numero_marco = 0;
    
    // LOG OBLIGATORIO - LIBERACIÓN DE MARCO
    log_info(memoria->logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s", query_id, marco_victima, marco->file_tag->nombre_file, marco->file_tag->tag);
    
    marco->file_tag = NULL;
    marco->ocupado = false;
    
    return marco_victima;
}

uint32_t memoria_reemplazar_clock_m(t_memoria_interna* memoria, uint32_t query_id, int fd_storage) {
    
    while (true) {
        
        // FASE 1: Buscar (R=0, M=0) SIN modificar bits

        uint32_t posicion_inicial_fase1 = memoria->clock_puntero;
        bool encontrado_fase1 = false;

        log_trace(memoria->logger, "Query %d: CLOCK-M Fase 1 - Buscando (R=0, M=0) desde posición %d", query_id, posicion_inicial_fase1);

        do {
            t_marco* marco = memoria->marcos[memoria->clock_puntero];
            
            if (marco->ocupado) {
                t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, marco->file_tag);
                if (tabla != NULL) {
                    t_pagina* pagina = memoria_obtener_pagina(tabla, marco->numero_pagina);
                    
                    if (pagina != NULL) {
                        log_trace(memoria->logger, "Query %d: CLOCK-M Fase 1 - Marco %d: (R=%d, M=%d)", query_id, memoria->clock_puntero, pagina->referencia, pagina->modificacion); 

                        // Algoritmo CLOCK-M: Buscar (R=0, M=0) sin modificar bit R. En caso de encontrar, reemplazar
                        if (pagina->referencia == 0 && pagina->modificacion == 0) {
                            encontrado_fase1 = true;
                            
                            uint32_t victima = memoria->clock_puntero;
                            
                            // LOG OBLIGATORIO - REEMPLAZO ALGORITMO
                            log_info(memoria->logger, "## Query %d: Se reemplaza la página %s:%s/%d (CLOCK-M Fase 1: R=0, M=0)", query_id, marco->file_tag->nombre_file, marco->file_tag->tag, marco->numero_pagina);
                            
                            // Liberar la página
                            pagina->presente = false;
                            pagina->numero_marco = 0;
                        
                            // LOG OBLIGATORIO - LIBERACIÓN DE MARCO    
                            log_info(memoria->logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s", query_id, victima, marco->file_tag->nombre_file, marco->file_tag->tag);
                            
                            marco->file_tag = NULL;
                            marco->ocupado = false;

                            // Avanzamos el puntero
                            memoria->clock_puntero = (memoria->clock_puntero + 1) % memoria->cantidad_marcos;
                            
                            return victima;
                        }
                    }
                }
            }

            // Avanzar puntero (SIN modificar bits en Fase 1)
            memoria->clock_puntero = (memoria->clock_puntero + 1) % memoria->cantidad_marcos;

        } while (memoria->clock_puntero != posicion_inicial_fase1 && !encontrado_fase1);

        // Si encontró en Fase 1, ya retornó arriba
        // Si no encontró, continuar a Fase 2

        // FASE 2: Buscar (R=0, M=1) CAMBIANDO R=1 a R=0

        uint32_t posicion_inicial_fase2 = memoria->clock_puntero;
        bool encontrado_fase2 = false;
        
        log_trace(memoria->logger, "Query %d: CLOCK-M Fase 2 - Buscando (R=0, M=1) cambiando R desde posición %d", query_id, posicion_inicial_fase2);
        
        do {
            t_marco* marco = memoria->marcos[memoria->clock_puntero];
            
            if (marco->ocupado) {
                t_tabla_paginas* tabla = memoria_obtener_tabla(memoria, marco->file_tag);
                if (tabla != NULL) {
                    t_pagina* pagina = memoria_obtener_pagina(tabla, marco->numero_pagina);
                    
                    if (pagina != NULL) {
                        log_trace(memoria->logger, "Query %d: CLOCK-M Fase 2 - Marco %d: (R=%d, M=%d)", query_id, memoria->clock_puntero, pagina->referencia, pagina->modificacion);
                        
                        // Si R=1, cambiar a R=0
                        if (pagina->referencia == 1) {
                            pagina->referencia = 0;
                            log_trace(memoria->logger, "Query %d: CLOCK-M Fase 2 - Marco %d: R cambiado de 1 a 0", query_id, memoria->clock_puntero);
                        }
                        
                        // Buscar (R=0, M=1) después de potencialmente haber cambiado R
                        if (pagina->referencia == 0 && pagina->modificacion == 1) {
                            // Encontrado en Fase 2
                            encontrado_fase2 = true;
                            
                            // LOG OBLIGATORIO - REEMPLAZO ALGORITMO
                            log_info(memoria->logger, "## Query %d: Se reemplaza la página %s:%s/%d (CLOCK-M Fase 2: R=0, M=1)", query_id, marco->file_tag->nombre_file, marco->file_tag->tag, marco->numero_pagina);
                            
                            bool escritura_exitosa = escribir_pagina_modificada_storage(memoria, marco, pagina, query_id, fd_storage, memoria->logger);

                            if (!escritura_exitosa) {
                                // ERROR: No se pudo escribir la página modificada
                                log_error(memoria->logger, "Query %d: ERROR - No se pudo persistir página modificada antes de reemplazo. Se perderían datos. Abortando operación de memoria.", query_id);
                                return UINT32_MAX;  // Señal de error
                            }

                            uint32_t victima = memoria->clock_puntero;
                            
                            // Liberar la página
                            pagina->presente = false;
                            pagina->numero_marco = 0;
                            
                            // LOG OBLIGATORIO - LIBERACIÓN DE MARCO
                            log_info(memoria->logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s", query_id, victima, marco->file_tag->nombre_file, marco->file_tag->tag);
                            
                            marco->file_tag = NULL;
                            marco->ocupado = false;
                            
                            // Avanzar puntero
                            memoria->clock_puntero = (memoria->clock_puntero + 1) % memoria->cantidad_marcos;
                            
                            return victima;
                        }
                    }
                }
            }
            
            // Avanzar puntero
            memoria->clock_puntero = (memoria->clock_puntero + 1) % memoria->cantidad_marcos;
            
        } while (memoria->clock_puntero != posicion_inicial_fase2 && !encontrado_fase2);
        
        // Si llegamos aquí sin encontrar en Fase 2, volver a Fase 1 (ahora todos los bits R están en 0, así que Fase 1 encontrará algo)
        log_trace(memoria->logger, "Query %d: CLOCK-M Fase 2 completada sin encontrar, volviendo a Fase 1", query_id);

    }
}

bool escribir_pagina_modificada_storage(t_memoria_interna* memoria, t_marco* marco, t_pagina* pagina, uint32_t query_id, int fd_storage, t_log* logger) {

    if (!pagina->modificada) return true;
    
    log_debug(logger, "Query %d: Escribiendo página modificada %s:%s/%d antes de reemplazo", query_id, marco->file_tag->nombre_file, marco->file_tag->tag, marco->numero_pagina);
    
    // Armamos buffer para enviar al Storage
    // uint32_t buffer_size = sizeof(uint32_t) * 4 + sizeof(uint32_t) + strlen(marco->file_tag->nombre_file) + 1 + sizeof(uint32_t) + strlen(marco->file_tag->tag) + 1 + memoria->tam_pagina;
    
    // Armamos buffer con query_id, file, tag, direccion_base, tamanio_contenido, contenido
    uint32_t buffer_size = sizeof(uint32_t) * 3 +                        // query_id, direccion_base, tamanio_contenido
                          sizeof(uint32_t) + strlen(marco->file_tag->nombre_file) + 1 + 
                          sizeof(uint32_t) + strlen(marco->file_tag->tag) + 1 + 
                          memoria->tam_pagina;

    t_buffer* buffer = buffer_create(buffer_size);
    int offset = 0;

    /*
    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_uint32(buffer, &offset, WRITE);
    buffer_add_string(buffer, &offset, marco->file_tag->nombre_file);
    buffer_add_string(buffer, &offset, marco->file_tag->tag);
    buffer_add_uint32(buffer, &offset, marco->numero_pagina);
    buffer_add_uint32(buffer, &offset, memoria->tam_pagina);*/

    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_string(buffer, &offset, marco->file_tag->nombre_file);
    buffer_add_string(buffer, &offset, marco->file_tag->tag);
    buffer_add_uint32(buffer, &offset, marco->numero_pagina);           // direccion_base (número de bloque)
    buffer_add_uint32(buffer, &offset, memoria->tam_pagina);            // tamanio_contenido
    
    buffer->stream = realloc(buffer->stream, offset + memoria->tam_pagina);

    if (!buffer->stream) {
        log_error(logger, "Query %d: Error en realloc del buffer para escribir página modificada", query_id);
        free(buffer);
        return false;
    }

    memcpy(buffer->stream + offset, marco->contenido, memoria->tam_pagina);
    offset += memoria->tam_pagina;
    buffer->size = offset;
    
    t_paquete* paquete = crear_paquete(WRITE, buffer);
    enviar_paquete(logger, paquete, fd_storage);
    eliminar_paquete(paquete);
    
    // Recibimos confirmación del Storage
    t_paquete* resp = recibir_paquete(logger, fd_storage);

    if (!resp) {
        log_error(logger, "Query %d: ERROR - Storage no respondió al escribir página modificada en reemplazo. Desconexión detectada.", query_id);
        return false;
    }

    if (resp->codigo_operacion != OPERATION_OK) {
        log_error(logger, "Query %d: ERROR - Storage no pudo escribir página modificada en reemplazo", query_id);
        eliminar_paquete(resp);
        return false;
    }
    
    log_info(logger, "Query %d: Página modificada %s:%s/%d escrita exitosamente en Storage", query_id, marco->file_tag->nombre_file, marco->file_tag->tag, marco->numero_pagina);

    eliminar_paquete(resp);
    
    // Marcamos como no modificada si la escritura fue exitosa
    pagina->modificada = false;
    pagina->modificacion = 0;

    return true;
}

// ===================== AUXILIARES ====================

void memoria_liberar_marcos_file_tag(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t query_id) {
    
    pthread_mutex_lock(&memoria->mutex_memoria);
    
    for (uint32_t i = 0; i < memoria->cantidad_marcos; i++) {
        t_marco* marco = memoria->marcos[i];
        if (marco->ocupado && marco->file_tag != NULL && 
            file_tag_comparar(marco->file_tag, file_tag)) {
            
            // LOG OBLIGATORIO - LIBERACIÓN DE MARCO
            log_info(memoria->logger, "Query %d: Se libera el Marco: %d perteneciente al - File: %s - Tag: %s", query_id, i, file_tag->nombre_file, file_tag->tag);
            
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

void* solicitar_bloque_storage(t_log* logger, int fd_storage, t_file_tag* file_tag, uint32_t numero_pagina, uint32_t tam_pagina, uint32_t query_id, op_code_t* error_code) {
    
    log_info(logger, "Query %d: Solicitando bloque %d de %s:%s al Storage", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag);
    
    // Calcular tamaño del buffer
    // uint32_t buffer_size = sizeof(uint32_t) * 4 + sizeof(uint32_t) + strlen(file_tag->nombre_file) + 1 + sizeof(uint32_t) + strlen(file_tag->tag) + 1; // query_id, tipo, num_pag, tamanio
    
    // Calcular tamaño del buffer
    // Storage espera: query_id, file, tag, direccion_base (bloque), tamanio
    uint32_t buffer_size = sizeof(uint32_t) * 3 +                        // query_id, direccion_base, tamanio
                          sizeof(uint32_t) + strlen(file_tag->nombre_file) + 1 +
                          sizeof(uint32_t) + strlen(file_tag->tag) + 1;

    t_buffer* buffer = buffer_create(buffer_size);
    int offset = 0;
    /*
    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_uint32(buffer, &offset, READ);
    buffer_add_string(buffer, &offset, file_tag->nombre_file);
    buffer_add_string(buffer, &offset, file_tag->tag);
    buffer_add_uint32(buffer, &offset, numero_pagina);  // Número de bloque lógico
    buffer_add_uint32(buffer, &offset, tam_pagina);     // Tamaño completo del bloque
    */

    buffer_add_uint32(buffer, &offset, query_id);
    buffer_add_string(buffer, &offset, file_tag->nombre_file);
    buffer_add_string(buffer, &offset, file_tag->tag);
    buffer_add_uint32(buffer, &offset, numero_pagina);  // direccion_base (número de bloque)
    buffer_add_uint32(buffer, &offset, tam_pagina);     // tamaño a leer
    
    t_paquete* paquete = crear_paquete(READ, buffer);
    enviar_paquete(logger, paquete, fd_storage);
    eliminar_paquete(paquete);
    
    // Recibir respuesta del Storage
    t_paquete* respuesta = recibir_paquete(logger, fd_storage);
    if (respuesta == NULL) {
        log_error(logger, "Query %d: Storage no respondió al solicitar bloque %d de %s:%s. Desconexión detectada.", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag);
        if (error_code) *error_code = OPERATION_ERROR;
        return NULL;
    }
    
    if (respuesta->codigo_operacion == LIMITE_EXCEDIDO) {
        log_error(logger, "Query %d: Storage informó lectura fuera de límite para bloque %d de %s:%s", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag);
        if (error_code) *error_code = LIMITE_EXCEDIDO;
        eliminar_paquete(respuesta);
        return NULL;
    }

    if (respuesta->codigo_operacion != READ_RESPONSE) {
        log_error(logger, "Query %d: Storage devolvió error (op_code=%d) al leer bloque %d de %s:%s", query_id, respuesta->codigo_operacion, numero_pagina, file_tag->nombre_file, file_tag->tag);
        if (error_code) *error_code = respuesta->codigo_operacion;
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

    if (!contenido) {
        log_error(logger, "Query %d: Error alocando memoria para contenido del bloque", query_id);
        free(resp_file);
        free(resp_tag);
        eliminar_paquete(respuesta);
        if (error_code) *error_code = OPERATION_ERROR;
        return NULL;
    }

    memcpy(contenido, respuesta->buffer->stream + resp_offset, resp_tamanio);
    
    log_info(logger, "Query %d: Bloque %d de %s:%s recibido desde Storage (%u bytes)", query_id, numero_pagina, file_tag->nombre_file, file_tag->tag, resp_tamanio);
    
    if (error_code) *error_code = OPERATION_OK;

    free(resp_file);
    free(resp_tag);
    eliminar_paquete(respuesta);
    
    return contenido;
}

const char* algoritmo_to_string(t_algoritmo_reemplazo alg) {
    switch (alg) {
        case LRU:   return "LRU";
        case CLOCK_M: return "CLOCK-M";
        default:    return "DESCONOCIDO";
    }
}