#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <limits.h>
#include <unistd.h>

#include "bmp.h"

#define FILE_PATUAL "PATUAL.TXT"
#define FILE_TAREFA "TAREFA"
#define FILE_SAIDA "output_completo.bmp"

#define LARGURA 1024
#define ALTURA 768
#define PIXELS (LARGURA * ALTURA)

typedef struct { int x0, y0, w, h; } Celula;

static const Celula CELULAS[5] = {
    {   0,   0, 341, 384 },
    { 341,   0, 341, 384 },
    { 682,   0, 342, 384 },
    {   0, 384, 512, 384 },
    { 512, 384, 512, 384 }
};

static const int PRIORIDADE_DM[5] = {0, 1, 2, 3, 4};

int LerPatual(long long *pos);
int GravarPatual(long long pos);
int LerTarefa(int *tarefa);
int GravarTarefa(int tarefa);