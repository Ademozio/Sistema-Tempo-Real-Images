#include "tarefa_comum.h"
#include <fcntl.h>
#include <sys/stat.h>

int LerPatual(long long *pos) {
    FILE *f = fopen(FILE_PATUAL, "r");
    if (!f) {
        return -1;
    }
    if (fscanf(f, "%lld", pos) != 1) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

int GravarPatual(long long pos) {
    FILE *f = fopen(FILE_PATUAL, "w");
    if (!f) {
        fprintf(stderr, "Erro ao gravar %s\n", FILE_PATUAL);
        return -1;
    }
    fprintf(f, "%lld", pos);
    fclose(f);
    return 0;
}

int LerTarefa(int *tarefa) {
    FILE *f = fopen(FILE_TAREFA, "r");
    if (!f) {
        return -1;
    }
    if (fscanf(f, "%d", tarefa) != 1) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

int GravarTarefa(int tarefa) {
    FILE *f = fopen(FILE_TAREFA, "w");
    if (!f) {
        fprintf(stderr, "Erro ao gravar %s\n", FILE_TAREFA);
        return -1;
    }
    fprintf(f, "%d", tarefa);
    fclose(f);
    return 0;
}