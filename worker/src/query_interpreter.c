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
        log_info(logger, "## Query %d: FETCH - Program Counter: %d - Instrucción: %s", query_id, program_counter, linea);
        op_code_t op = str_to_op(instruccion[0]);
        if (op == INVALID) {
            log_warning(logger, "Instrucción inválida o vacía");
            return;
        }
        if(op != END)
            realizar_instruccion(logger, op, instruccion[1], query_id, conexion_storage);
        else{
            // Acá agregar envío END a master
            // Podemos hacer que realizar_query() devuelva op_code_t: END y se envío info a master
        }
        string_array_destroy(instruccion);
        program_counter++;
    }
    fclose(query);
}


void realizar_instruccion(t_log* logger, op_code_t op, char* linea, int query_id, int conexion_storage){
    char **instruccion;
    t_buffer* buffer = buffer_create(0);
	int offset = 0;

    // Creamos el buffer según la instruccion
    if(op != TAG){
        instruccion = string_n_split(linea, 2, ":"); 
        buffer_add_string(buffer, &offset, instruccion[0]); // nombre_file
        log_info(logger, "Nombre file: %s", instruccion[0]);
        if(op == CREATE || op == COMMIT || op == DELETE || op == FLUSH){
            buffer_add_string(buffer, &offset, instruccion[1]); // tag
            log_info(logger, "Tag: %s", instruccion[1]);
        }else{ // TRUNCATE, WRITE, READ
            instruccion = string_n_split(instruccion[1], 3, " ");
            buffer_add_string(buffer, &offset, instruccion[0]); // tag
            log_info(logger, "Tag: %s", instruccion[0]);
	        buffer_add_uint32(buffer, &offset, (uint32_t)atoi(instruccion[1])); // tamaño o dirección_base
            log_info(logger, "Tamaño/dirección base: %d", (uint32_t)atoi(instruccion[1]));
            if(op == WRITE){ // WRITE
                buffer_add_string(buffer, &offset, instruccion[2]); // contenido
                log_info(logger, "Contenido: %s", instruccion[2]);
            }
            if(op == READ){ // READ
                buffer_add_uint32(buffer, &offset, (uint32_t)atoi(instruccion[2])); // tamaño
                log_info(logger, "Tamaño: %d", (uint32_t)atoi(instruccion[2]));
            }
        }
    }else { // TAG
        instruccion = string_n_split(linea, 2, " ");
        char **origen = string_n_split(instruccion[0], 2, ":");
        char **destino = string_n_split(instruccion[1], 2, ":");
        log_info(logger, "Tag origen - Nombre file: %s, Tag: %s ", origen[0], origen[1]);
        log_info(logger, "Tag destino - Nombre file: %s, Tag: %s ", destino[0], destino[1]);
        
        buffer_add_string(buffer, &offset, origen[0]); // nombre_file_origen
        log_info(logger, "Nombre file origen: %s", origen[0]);
	    buffer_add_string(buffer, &offset, origen[1]); // tag_origen
        log_info(logger, "Tag origen: %s", origen[1]);
        buffer_add_string(buffer, &offset, destino[0]); // nombre_file_destino
        log_info(logger, "Nombre file destino: %s", destino[0]);
	    buffer_add_string(buffer, &offset, destino[1]); // tag_destino
        log_info(logger, "Tag destino: %s", destino[1]);

        string_array_destroy(origen);
        string_array_destroy(destino);
    }
    string_array_destroy(instruccion);

    /* 
        ACA TENEMOS EL BUFFER ARMADO SEGUN LA INSTRUCCION.
        Las instrucciones que requieran leer la memoria interna pueden ir acá
        (WRITE, READ, FLUSH)
    */

    // Enviamos el paquete
    t_paquete* paquete = crear_paquete(op, buffer);
	enviar_paquete(logger, paquete, conexion_storage);
	eliminar_paquete(paquete);

    // Validamos respuesta
    t_paquete* resp = recibir_paquete(logger, conexion_storage);
    if (!resp) { 
        log_error(logger, "## Query %d: No se recibió respuesta", query_id); 
        return; 
    }
	if (resp->codigo_operacion == OPERATION_OK) 
        log_info(logger, "## Query %d: Instrucción realizada: %s", query_id, op_to_str(op));
	else 
        log_warning(logger, "## Query %d: Respuesta inesperada op_code_t = %d", query_id, resp->codigo_operacion);
	
    eliminar_paquete(resp);
}


op_code_t str_to_op(const char* str) {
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

const char* op_to_str(op_code_t op) {
    switch(op) {
        case CREATE:    return "CREATE";
        case TRUNCATE:  return "TRUNCATE";
        case WRITE:     return "WRITE";
        case READ:      return "READ";
        case TAG:       return "TAG";
        case COMMIT:    return "COMMIT";
        case FLUSH:     return "FLUSH";
        case DELETE:    return "DELETE";
        case END:       return "END";
        default:        return "UNKNOWN";
    }
}
