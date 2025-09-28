#include "instrucciones_query.h"
#include "utils/conexiones.h"

void instruccion_create(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage){
// Formato: CREATE <NOMBRE_FILE>:<TAG>
// La instrucción CREATE solicitará al módulo Storage la creación de un nuevo File con el Tag recibido por parámetro y con tamaño 0.

// Log de inicio
log_info(logger, "Query %d: CREATE - File: %s, Tag: %s", query_id, nombre_file, tag);

// Creo buffer inicial
t_buffer* buffer = buffer_create(1);  // tamaño inicial pequeño
int offset = 0;

// Agrego datos al buffer (nombre_file y tag)
buffer_add_string(buffer, &offset, nombre_file);
buffer_add_string(buffer, &offset, tag);

// Creo paquete con op_code CREATE
t_paquete* paquete = crear_paquete(CREATE, buffer);

// Envío paquete al módulo Storage
enviar_paquete(logger, paquete, conexion_storage);

// Libero memoria del paquete
eliminar_paquete(paquete);

log_info(logger, "Query %d: CREATE enviado al Storage correctamente", query_id);

}

void instruccion_truncate(t_log* logger, char* nombre_file, char* tag, int tamaño, int query_id, int conexion_storage){
// Formato: TRUNCATE <NOMBRE_FILE>:<TAG> <TAMAÑO>
// La instrucción TRUNCATE solicitará al módulo Storage la modificación del tamaño del File y Tag indicados, 
// asignando el tamaño recibido por parámetro (deberá ser múltiplo del tamaño de bloque).

}

void instruccion_write(t_log* logger, char* nombre_file, char* tag, int direccion_base, char* contenido, int query_id, int conexion_storage){
// Formato: WRITE <NOMBRE_FILE>:<TAG> <DIRECCIÓN BASE> <CONTENIDO>
// La instrucción WRITE escribirá en la Memoria Interna los bytes correspondientes a partir de la dirección base del File:Tag. 
// En caso de que la Memoria Interna no cuente con todas las páginas necesarias para satisfacer la operación, deberá solicitar el contenido faltante al módulo Storage.

}

void instruccion_read(t_log* logger, char* nombre_file, char* tag, int direccion_base, int tamaño, int query_id, int conexion_storage){
// Formato: READ <NOMBRE_FILE>:<TAG> <DIRECCIÓN BASE> <TAMAÑO>
// La instrucción READ leerá de la Memoria Interna los bytes correspondientes a partir de la dirección base del File y Tag pasados por parámetro, 
// y deberá enviar dicha información al módulo Master.
// En caso de que la Memoria Interna no cuente con todas las páginas necesarias para satisfacer la operación, deberá solicitar el contenido faltante al módulo Storage.

}

void instruccion_tag(t_log* logger, char* nombre_file_origen, char* tag_origen, char* nombre_file_destino, char* tag_destino, int query_id, int conexion_storage){
// Formato: TAG <NOMBRE_FILE_ORIGEN>:<TAG_ORIGEN> <NOMBRE_FILE_DESTINO>:<TAG_DESTINO>
// La instrucción TAG solicitará al módulo Storage la creación un nuevo File:Tag a partir del File y Tag origen pasados por parámetro.

}

void instruccion_commit(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage){
// Formato: COMMIT <NOMBRE_FILE>:<TAG>
// La instrucción COMMIT, le indicará al Storage que no se realizarán más cambios sobre el File y Tag pasados por parámetro. 

}

void instruccion_flush(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage){
// Formato: FLUSH <NOMBRE_FILE>:<TAG>
// Persistirá todas las modificaciones realizadas en Memoria Interna de un File:Tag en el Storage.
// Nota: Esta instrucción también deberá ser ejecutada implícitamente bajo las siguientes situaciones:
// - Previo a la ejecución de un COMMIT.
// - Previo a realizar el desalojo de la Query del Worker (para todos los File:Tag eventualmente modificados)

}

void instruccion_delete(t_log* logger, char* nombre_file, char* tag, int query_id, int conexion_storage){
// Formato: DELETE <NOMBRE_FILE>:<TAG>
// La instrucción DELETE solicitará al módulo Storage la eliminación del File:Tag correspondiente.

}

void instruccion_end(t_log* logger, int query_id){
// Formato: END
// Esta instrucción da por finalizada la Query y le informa al módulo Master el fin de la misma.

}
