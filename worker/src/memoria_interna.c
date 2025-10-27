#include "memoria_interna.h"

t_file_tag* file_tag_crear(char* file_origen, char* tag_origen){
    t_file_tag* file_tag = malloc(sizeof(t_file_tag));
    if (file_tag == NULL) {
        return NULL;
    }
    file_tag->nombre_file = strdup(file_origen);
    file_tag->tag = strdup(tag_origen);
    return file_tag;
}

char* memoria_leer(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, int32_t tamanio, uint32_t query_id){
    
}

int memoria_escribir(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t direccion_base, void* contenido, uint32_t tamanio, uint32_t query_id){

}

int file_tag_destruir(t_file_tag* file_tag){

}

t_tabla_paginas* memoria_obtener_tabla(t_memoria_interna* memoria, t_file_tag* file_tag){

}

void memoria_liberar_marcos_file_tag(t_memoria_interna* memoria, t_file_tag* file_tag, uint32_t query_id){

}

void memoria_destruir(t_memoria_interna* memoria){

}

t_memoria_interna* memoria_crear(uint32_t tam_memoria, uint32_t block_size, uint32_t retardo_memoria, t_algoritmo_reemplazo algoritmo_reemplazo, t_log* logger){

}
