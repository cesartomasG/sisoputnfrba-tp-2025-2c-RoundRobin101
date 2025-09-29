#include "innit.h"
#include <stdio.h>
#include <commons/log.h>
#include <commons/config.h>
#include "query_interpreter.h"



int main() {
    t_config* config = iniciar_config("worker.config");
    t_log* logger = iniciar_logger(config_get_string_value(config, "LOG_LEVEL"));

	char *path_scripts = config_get_string_value(config, "PATH_SCRIPTS");
    log_info(logger, "Path de scripts: %s", path_scripts);

    realizar_query(logger, "tests/query_test.txt", 1, 0);

    char *token = "<TAG>";
    char *token2 = "<ASSAFSAF> 132323 adssad";
    printf("\nToken: '%s':\n", token); 

    char **partes = string_n_split(token, 3, " ");
    printf("Partes:\n");
        for (int i = 0; partes[i] != NULL; i++) {
            printf("- '%s'", partes[i]);
            if (partes[i + 1] != NULL) {
                printf("\n");
            }
        }
    printf("\n");

    partes = string_n_split(token2, 3, " ");
    printf("Partes 2:\n");
        for (int i = 0; partes[i] != NULL; i++) {
            printf("- '%s'", partes[i]);
            if (partes[i + 1] != NULL) {
                printf("\n");
            }
        }
    printf("\n");
    string_array_destroy(partes);

    //instruccion_create(logger, "archivo1", "tagA");
    //instruccion_truncate(logger, "archivo1", "tagA", 100);
    //instruccion_write(logger, "archivo1", "tagA", 0, "Hola mundo");
    //instruccion_read(logger, "archivo1", "tagA", 0, 5);
    //instruccion_tag(logger, "archivo1", "tagA", "archivo2", "tagB");
    //instruccion_commit(logger, "archivo1", "tagA");
    //instruccion_flush(logger, "archivo1", "tagA");
    //instruccion_delete(logger, "archivo1", "tagA");
    //instruccion_end(logger);
    return 0;
}