#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <errno.h>
#include <limits.h>
#include <unistd.h>
#include <signal.h>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>

#include "Parametros.h"
#include "bmp.h"

const Tarefa TAREFAS[NTAREFAS] = {
    { "TASK1", "imagens/image1.bmp", 50, 2, 90 },
    { "TASK2", "imagens/image2.bmp", 40, 3, 95 },
    { "TASK3", "imagens/image3.bmp", 30, 7, 100 },
    { "TASK4", "imagens/image4.bmp", 45, 8, 115 },
    { "TASK5", "imagens/image5.bmp", 20, 9, 125 },
};

const Celula CELULAS[NTAREFAS] = {
    { 0, 0, 341, 384 },
    { 341, 0, 341, 384 },
    { 682, 0, 342, 384 },
    { 0, 384, 512, 384 },
    { 512, 384, 512, 384 },
};

const uint8_t CORES[NTAREFAS][3] = {
    { 0x4e, 0x79, 0xa7 },
    { 0xf2, 0x8e, 0x2b },
    { 0xe1, 0x57, 0x59 },
    { 0x76, 0xb7, 0xb2 },
    { 0x59, 0xa1, 0x4f },
};

Imagem g_src[NTAREFAS];

int g_overlay;
int g_blend;
int g_labels;

const char *NomeAlg(int alg)
{
    return (alg == ALG_RM) ? "RM (Rate Monotonic)" : "DM (Deadline Monotonic)";
}

const char *SiglaAlg(int alg)
{
    return (alg == ALG_RM) ? "rm" : "dm";
}

int Glifo(char c, uint8_t out[7])
{
    static const uint8_t G0[7] = { 0x0E,0x11,0x13,0x15,0x19,0x11,0x0E };
    static const uint8_t G1[7] = { 0x04,0x0C,0x04,0x04,0x04,0x04,0x0E };
    static const uint8_t G2[7] = { 0x0E,0x11,0x01,0x02,0x04,0x08,0x1F };
    static const uint8_t G3[7] = { 0x1F,0x02,0x04,0x02,0x01,0x11,0x0E };
    static const uint8_t G4[7] = { 0x02,0x06,0x0A,0x12,0x1F,0x02,0x02 };
    static const uint8_t G5[7] = { 0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E };
    static const uint8_t G6[7] = { 0x06,0x08,0x10,0x1E,0x11,0x11,0x0E };
    static const uint8_t G7[7] = { 0x1F,0x01,0x02,0x04,0x08,0x08,0x08 };
    static const uint8_t G8[7] = { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E };
    static const uint8_t G9[7] = { 0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C };
    static const uint8_t GT[7] = { 0x1F,0x04,0x04,0x04,0x04,0x04,0x04 };
    static const uint8_t GR[7] = { 0x1E,0x11,0x11,0x1E,0x14,0x12,0x11 };
    static const uint8_t GM[7] = { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 };
    static const uint8_t GD[7] = { 0x1E,0x11,0x11,0x11,0x11,0x11,0x1E };
    static const uint8_t GE[7] = { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F };
    static const uint8_t GX[7] = { 0x11,0x11,0x0A,0x04,0x0A,0x11,0x11 };
    static const uint8_t GB[7] = { 0x04,0x04,0x04,0x04,0x04,0x00,0x04 };
    static const uint8_t GSP[7] = { 0,0,0,0,0,0,0 };
    const uint8_t *g = NULL;

    switch (c) {
    case '0': g = G0; break;
    case '1': g = G1; break;
    case '2': g = G2; break;
    case '3': g = G3; break;
    case '4': g = G4; break;
    case '5': g = G5; break;
    case '6': g = G6; break;
    case '7': g = G7; break;
    case '8': g = G8; break;
    case '9': g = G9; break;
    case 'T': g = GT; break;
    case 'R': g = GR; break;
    case 'M': g = GM; break;
    case 'D': g = GD; break;
    case 'E': g = GE; break;
    case 'X': g = GX; break;
    case '!': g = GB; break;
    case ' ': g = GSP; break;
    default: return 0;
    }
    memcpy(out, g, 7);
    return 1;
}

void ColocarPixel(Imagem *im, int x, int y, uint8_t r, uint8_t g, uint8_t b)
{
    if (x < 0 || y < 0 || x >= im->w || y >= im->h)
        return;
    size_t i = ((size_t)y * (size_t)im->w + (size_t)x) * 3u;
    im->px[i + 0] = r;
    im->px[i + 1] = g;
    im->px[i + 2] = b;
}

void DesenharTexto(Imagem *im, int x, int y, const char *txt, int esc,
                   uint8_t r, uint8_t g, uint8_t b)
{
    int cx = x;

    for (const char *p = txt; *p; p++) {
        uint8_t gl[7];
        if (Glifo(*p, gl)) {
            for (int row = 0; row < 7; row++)
                for (int col = 0; col < 5; col++)
                    if (gl[row] & (1 << (4 - col)))
                        for (int dy = 0; dy < esc; dy++)
                            for (int dx = 0; dx < esc; dx++)
                                ColocarPixel(im, cx + col * esc + dx + 1,
                                             y + row * esc + dy + 1, 0, 0, 0);
        }
        cx += 6 * esc;
    }
    cx = x;
    for (const char *p = txt; *p; p++) {
        uint8_t gl[7];
        if (Glifo(*p, gl)) {
            for (int row = 0; row < 7; row++)
                for (int col = 0; col < 5; col++)
                    if (gl[row] & (1 << (4 - col)))
                        for (int dy = 0; dy < esc; dy++)
                            for (int dx = 0; dx < esc; dx++)
                                ColocarPixel(im, cx + col * esc + dx,
                                             y + row * esc + dy, r, g, b);
        }
        cx += 6 * esc;
    }
}
