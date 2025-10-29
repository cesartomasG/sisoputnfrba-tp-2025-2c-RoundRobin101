#include "memoria_interna.h"

// ===================== FUNCIONES DE FILE:TAG ====================

t_file_tag* crear_file_tag(char* nombre_file, char* tag){

    t_file_tag* ft = malloc(sizeof(t_file_tag));
    ft->nombre_file = strdup(nombre_file);
    ft->tag = strdup(tag);
    return ft;

}

void destruir_file_tag(t_file_tag* file_tag){

    if(file_tag == NULL) return;
    free(file_tag->nombre_file);
    free(file_tag->tag);
    free(file_tag);

}

bool comparar_file_tag(t_file_tag* ft1, t_file_tag* ft2) {
    
    if (ft1 == NULL || ft2 == NULL) return false;
    return strcmp(ft1->nombre_file, ft2->nombre_file) == 0 && strcmp(ft1->tag, ft2->tag) == 0;
}

char* file_tag_to_string(t_file_tag* file_tag) {
    char* resultado = malloc(strlen(file_tag->nombre_file) + strlen(file_tag->tag) + 2);
    sprintf(resultado, "%s:%s", file_tag->nombre_file, file_tag->tag);
    return resultado;
}

// ===================== CREACION Y DESTRUCCION DE MEMORIA ====================

t_memoria_interna* crear_memoria(uint32_t tam_memoria, uint32_t tam_pagina, uint32_t retardo_memoria, t_algoritmo_reemplazo algoritmo_reemplazo, t_log* logger) {
    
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

void destruir_memoria(t_memoria_interna* memoria) {
    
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
    free(memoria->algoritmo_reemplazo);
    
    pthread_mutex_unlock(&memoria->mutex_memoria);
    pthread_mutex_destroy(&memoria->mutex_memoria);
    
    free(memoria);
}

// ===================== GESTION DE TABLAS ====================

t_tabla_paginas* obtener_tabla_memoria(t_memoria_interna* memoria, t_file_tag* file_tag) {
    
    for (int i = 0; i < list_size(memoria->tablas_paginas); i++) {
        t_tabla_paginas* tabla = list_get(memoria->tablas_paginas, i);
        if (comparar_file_tag(tabla->file_tag, file_tag)) {
            return tabla;
        }
    }
    return NULL;
}

t_tabla_paginas* crear_tabla_memoria(t_memoria_interna* memoria, t_file_tag* file_tag) {
    
    t_tabla_paginas* tabla = malloc(sizeof(t_tabla_paginas));
    tabla->file_tag = crear_file_tag(file_tag->nombre_file, file_tag->tag);
    tabla->paginas = list_create();
    list_add(memoria->tablas_paginas, tabla);
    return tabla;
}

t_pagina* obtener_pagina_memoria(t_tabla_paginas* tabla, uint32_t numero_pagina) {
    
    for (int i = 0; i < list_size(tabla->paginas); i++) {
        t_pagina* pagina = list_get(tabla->paginas, i);
        if (pagina->numero_pagina == numero_pagina) {
            return pagina;
        }
    }
    return NULL;
}

