#ifndef PARAMETROS_H
#define PARAMETROS_H

#include <stdint.h>
#include "bmp.h"

#define NTAREFAS 5
#define LARGURA 1024
#define ALTURA 768
#define PIXELS ((long long)LARGURA * ALTURA)
#define HIPERPERIODO 1800
#define TICK_MS 10
#define TICK_NS ((long long)TICK_MS * 1000000LL)

#define ALG_RM 0
#define ALG_DM 1

typedef struct {
    const char *nome;
    const char *arquivo;
    int T;
    int C;
    int D;
} Tarefa;

extern const Tarefa TAREFAS[NTAREFAS];

typedef struct { int x0, y0, w, h; } Celula;

extern const Celula CELULAS[NTAREFAS];
extern const uint8_t CORES[NTAREFAS][3];

typedef struct {
    Imagem *overlay;
    Imagem *blend;
    uint8_t *dono;
    uint32_t *bsum;
    uint32_t *bcnt;
    long long escritas[NTAREFAS];
    long long dono_final[NTAREFAS];
    long long nao_escritos;
    int com_blend;
    int com_labels;
} Overlay;

extern Imagem g_src[NTAREFAS];
extern int g_overlay;
extern int g_blend;
extern int g_labels;

int Glifo(char c, uint8_t out[7]);
void ColocarPixel(Imagem *im, int x, int y, uint8_t r, uint8_t g, uint8_t b);
void DesenharTexto(Imagem *im, int x, int y, const char *txt, int esc,
                   uint8_t r, uint8_t g, uint8_t b);
const char *NomeAlg(int alg);
const char *SiglaAlg(int alg);

#endif
