// memoria_test.c - Prueba rápida de memoria interna
// Compilar: gcc -o test memoria_test.c memoria_interna.c utils/conexiones.c -lcommons -lpthread

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "memoria_interna.h"

// Mock simple de solicitar_bloque_storage
void* solicitar_bloque_storage(t_log* logger, int fd_storage, t_file_tag* file_tag, 
                                uint32_t numero_pagina, uint32_t tam_pagina, uint32_t query_id) {
    printf("MOCK: Solicitando bloque %d de %s:%s (%d bytes)\n", 
           numero_pagina, file_tag->nombre_file, file_tag->tag, tam_pagina);
    
    // Devolver bloque lleno de ceros
    void* contenido = calloc(1, tam_pagina);
    
    // Opcional: llenar con datos de prueba
    sprintf(contenido, "BLOQUE_%d_%s_%s", numero_pagina, file_tag->nombre_file, file_tag->tag);
    
    return contenido;
}

int main() {
    printf("=== TEST SIMPLE DE MEMORIA INTERNA ===\n\n");
    
    // 1. Crear logger
    t_log* logger = log_create("test.log", "TEST", true, LOG_LEVEL_INFO);
    
    // 2. Crear memoria: 512 bytes, páginas de 128 bytes, sin retardo
    printf("Creando memoria (512 bytes, páginas de 128 bytes)...\n");
    t_memoria_interna* memoria = memoria_crear(512, 128, 0, LRU, logger);
    printf("Memoria creada: %d marcos\n\n", memoria->cantidad_marcos);
    
    // 3. Crear File:Tag
    printf("Creando File:Tag...\n");
    t_file_tag* ft = file_tag_crear("MATERIAS", "BASE");
    printf("File:Tag creado: %s:%s\n\n", ft->nombre_file, ft->tag);
    
    // 4. Escribir datos
    printf("Escribiendo datos en memoria...\n");
    char* texto = "SISTEMAS_OPERATIVOS";
    bool resultado = memoria_escribir(memoria, ft, 0, texto, strlen(texto), 1, -1);
    printf("[%s] Escritura: %s\n\n", resultado ? "OK" : "FAIL", resultado ? "exitosa" : "fallida");
    
    // 5. Leer datos
    printf("Leyendo datos de memoria...\n");
    void* leido = memoria_leer(memoria, ft, 0, strlen(texto), 1, -1);
    if (leido) {
        printf("Datos leídos: %.*s\n", (int)strlen(texto), (char*)leido);
        printf("Coinciden: %s\n\n", memcmp(leido, texto, strlen(texto)) == 0 ? "SÍ" : "NO");
        free(leido);
    } else {
        printf("Lectura falló\n\n");
    }
    
    // 6. Probar múltiples File:Tags
    printf("Probando múltiples File:Tags...\n");
    t_file_tag* ft2 = file_tag_crear("ALUMNOS", "V1");
    char* texto2 = "JUAN_PEREZ";
    memoria_escribir(memoria, ft2, 0, texto2, strlen(texto2), 2, -1);
    
    void* leido2 = memoria_leer(memoria, ft2, 0, strlen(texto2), 2, -1);
    if (leido2) {
        printf("File:Tag 2 leído: %.*s\n\n", (int)strlen(texto2), (char*)leido2);
        free(leido2);
    }
    
    // 7. Verificar tablas de páginas
    printf("Verificando estructuras internas...\n");
    printf("Tablas de páginas: %d\n", list_size(memoria->tablas_paginas));
    
    for (int i = 0; i < list_size(memoria->tablas_paginas); i++) {
        t_tabla_paginas* tabla = list_get(memoria->tablas_paginas, i);
        printf("Tabla %d: %s:%s con %d páginas\n", 
               i, tabla->file_tag->nombre_file, tabla->file_tag->tag, list_size(tabla->paginas));
    }
    printf("\n");
    
    // 8. Probar lectura que cruce páginas
    printf("Probando lectura que cruza páginas...\n");
    char datos_grandes[200];
    memset(datos_grandes, 'X', 200);
    memoria_escribir(memoria, ft, 0, datos_grandes, 200, 3, -1);
    
    void* leido_grande = memoria_leer(memoria, ft, 0, 200, 3, -1);
    if (leido_grande) {
        printf("Lectura de 200 bytes OK (cruza 2 páginas de 128)\n");
        free(leido_grande);
    }
    printf("\n");
    
    // 9. Limpiar
    printf("Liberando recursos...\n");
    file_tag_destruir(ft);
    file_tag_destruir(ft2);
    memoria_destruir(memoria);
    log_destroy(logger);
    printf("Limpieza completa\n\n");
    
    printf("=== TEST COMPLETADO ===\n");
    return 0;
}