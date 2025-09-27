#include "query_interpreter.h"

void realizar_query(t_log* logger, char* path_query, int query_id, int conexion_storage){
    FILE* query = fopen(path_query, "r");
    if (query == NULL) {
        log_error(logger, "No se pudo abrir el archivo de query: %s", path_query);
        return;
    }
    log_info(logger, "## Query %d: Se recibe la Query. El path de operaciones es: %s", query_id, path_query);
    
    // Realizamos instruccion linea a linea
    char* linea = NULL;
    size_t len = 0;
    int program_counter = 0;
    while (getline(&linea, &len, query) != -1) {
        char **instruccion = string_n_split(linea, 2, " ");
        log_info(logger, "## Query %d: FETCH - Program Counter: %d - Instrucción: %s", query_id, program_counter, instruccion[0]);
        tipo_instruccion_t tipo_instruccion = obtener_tipo_instruccion(instruccion[0]);
        if (tipo_instruccion == INVALID) {
            log_warning(logger, "Instrucción inválida o vacía");
            return;
        }
        realizar_instruccion(logger, tipo_instruccion, instruccion[1], query_id, conexion_storage);
        log_info(logger, "Instrucción realizada: ## Query %d: - Instrucción realizada: %s\n", query_id, instruccion[0]);
        string_array_destroy(instruccion);
        program_counter++;
    }
    fclose(query);
}

tipo_instruccion_t obtener_tipo_instruccion(const char* str) {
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

void realizar_instruccion(t_log* logger, tipo_instruccion_t tipo_instruccion, char* linea, int query_id, int conexion_storage) {
    switch(tipo_instruccion) {
        case CREATE:
        case DELETE:
        case FLUSH:
        case COMMIT:
            {     
                char **instruccion = string_n_split(linea, 2, ":");
                log_info(logger, "Nombre file: %s, Tag: %s", instruccion[0], instruccion[1]);
                instruccion_create(logger, instruccion[0], instruccion[1], query_id, conexion_storage);
                string_array_destroy(instruccion);
            }
            break;
        case TRUNCATE:
            {
                char **nombre_file = string_n_split(linea, 2, ":");
                char **info = string_n_split(nombre_file[1], 2, " ");
                log_info(logger, "Nombre file: %s, Tag: %s, Tamaño: %s", nombre_file[0], info[0], info[1]);
                instruccion_truncate(logger, nombre_file[0], info[0], atoi(info[1]), query_id, conexion_storage);
                string_array_destroy(info);
                string_array_destroy(nombre_file);
            }
            break;
        case WRITE:
            {
                char **nombre_file = string_n_split(linea, 2, ":");
                char **tag_direccion_contenido = string_n_split(nombre_file[1], 3, " ");
                log_info(logger, "Query %d: Acción: WRITE - Dirección Física: %s - Valor: %s", query_id, tag_direccion_contenido[1], tag_direccion_contenido[2]);
                instruccion_write(logger, nombre_file[0], tag_direccion_contenido[0], atoi(tag_direccion_contenido[1]), tag_direccion_contenido[2], query_id, conexion_storage);
                string_array_destroy(nombre_file);
                string_array_destroy(tag_direccion_contenido);
            }
            break;
        case READ:
            {
                char **nombre_file = string_n_split(linea, 2, ":");
                char **info = string_n_split(nombre_file[1], 3, " ");
                log_info(logger, "Query %d: Acción: READ - Dirección Física: %s - Tamaño: %s", query_id, info[1], info[2]);
                instruccion_read(logger, nombre_file[0], info[0], atoi(info[1]), atoi(info[2]), query_id, conexion_storage);
                string_array_destroy(nombre_file);
                string_array_destroy(info);
            }
            break;
        case TAG:
            {
                char **tags = string_n_split(linea, 2, " ");
                char **tag_origen = string_n_split(tags[0], 2, ":");
                char **tag_destino = string_n_split(tags[1], 2, ":");
                string_array_destroy(tags);
                log_info(logger, "Tag origen - Nombre file: %s, Tag: %s ", tag_origen[0], tag_origen[1]);
                log_info(logger, "Tag destino - Nombre file: %s, Tag: %s ", tag_destino[0], tag_destino[1]);
                instruccion_tag(logger, tag_origen[0], tag_origen[1], tag_destino[0], tag_destino[1], query_id, conexion_storage);
                string_array_destroy(tag_origen);
                string_array_destroy(tag_destino);
            }
            break;
        case END:
            {
                instruccion_end(logger, query_id);
            }
            break;
        default:
            log_warning(logger, "Instrucción desconocida: %s", linea);
            break;
    }
}



