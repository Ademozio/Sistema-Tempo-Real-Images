#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "Processamento.h"

void RenderizarCelula(Imagem *dst, int tarefa, long long p0, long long p1,
                      const Imagem *src)
{
    const Celula *c = &CELULAS[tarefa];

    if (p0 < 0) p0 = 0;
    if (p1 > PIXELS) p1 = PIXELS;

    for (long long p = p0; p < p1; p++) {
        int sr = (int)(p / LARGURA);
        int sc = (int)(p % LARGURA);
        int dr = c->y0 + (sr * c->h) / ALTURA;
        int dc = c->x0 + (sc * c->w) / LARGURA;
        size_t si = (size_t)p * 3u;
        size_t di = ((size_t)dr * (size_t)LARGURA + (size_t)dc) * 3u;

        dst->px[di + 0] = src->px[si + 0];
        dst->px[di + 1] = src->px[si + 1];
        dst->px[di + 2] = src->px[si + 2];
    }
}

unsigned long ChecksumPixels(const Imagem *src, long long p0, long long p1)
{
    unsigned long s = 0;
    for (long long p = p0; p < p1; p++) {
        size_t i = (size_t)p * 3u;
        s += (unsigned long)src->px[i] +
             ((unsigned long)src->px[i + 1] << 8) +
             ((unsigned long)src->px[i + 2] << 16);
    }
    return s;
}

void FinalizarImagem(Imagem *im, int alg, const int perdeuJob0[NTAREFAS])
{
    (void)alg;

    for (int i = 0; i < NTAREFAS; i++) {
        const Celula *c = &CELULAS[i];
        uint8_t r = CORES[i][0], g = CORES[i][1], b = CORES[i][2];

        for (int t = 0; t < 2; t++) {
            for (int x = c->x0; x < c->x0 + c->w; x++) {
                ColocarPixel(im, x, c->y0 + t, r, g, b);
                ColocarPixel(im, x, c->y0 + c->h - 1 - t, r, g, b);
            }
            for (int y = c->y0; y < c->y0 + c->h; y++) {
                ColocarPixel(im, c->x0 + t, y, r, g, b);
                ColocarPixel(im, c->x0 + c->w - 1 - t, y, r, g, b);
            }
        }

        char rot[8];
        snprintf(rot, sizeof(rot), "T%d%s", i + 1, perdeuJob0[i] ? "!" : "");

        int tx = c->x0 + 10;
        int ty = c->y0 + 10;
        for (int y = ty - 4; y < ty + 7 * 3 + 4; y++)
            for (int x = tx - 4; x < tx + (int)strlen(rot) * 18 + 4; x++)
                ColocarPixel(im, x, y, 10, 10, 12);

        if (perdeuJob0[i])
            DesenharTexto(im, tx, ty, rot, 3, 255, 70, 70);
        else
            DesenharTexto(im, tx, ty, rot, 3, 240, 240, 240);
    }
}

void CriarOverlay(Overlay *o, int comBlend, int comLabels)
{
    memset(o, 0, sizeof(*o));
    o->com_blend = comBlend;
    o->com_labels = comLabels;

    o->overlay = (Imagem *)malloc(sizeof(Imagem));
    imagem_alocar(o->overlay, LARGURA, ALTURA, 0, 0, 0);
    o->dono = (uint8_t *)malloc((size_t)PIXELS);
    memset(o->dono, 0xFF, (size_t)PIXELS);

    if (comBlend) {
        o->blend = (Imagem *)malloc(sizeof(Imagem));
        imagem_alocar(o->blend, LARGURA, ALTURA, 0, 0, 0);
        o->bsum = (uint32_t *)calloc((size_t)PIXELS * 3u, sizeof(uint32_t));
        o->bcnt = (uint32_t *)calloc((size_t)PIXELS, sizeof(uint32_t));
    }
}

void LiberarOverlay(Overlay *o)
{
    if (o->overlay) {
        imagem_liberar(o->overlay);
        free(o->overlay);
        o->overlay = NULL;
    }
    if (o->blend) {
        imagem_liberar(o->blend);
        free(o->blend);
        o->blend = NULL;
    }
    free(o->dono);
    free(o->bsum);
    free(o->bcnt);
    o->dono = NULL;
    o->bsum = NULL;
    o->bcnt = NULL;
}

void EscreverOverlay(Overlay *o, const Imagem *src, int tarefa,
                     long long p0, long long p1)
{
    if (!o->overlay)
        return;

    if (p0 < 0) p0 = 0;
    if (p1 > PIXELS) p1 = PIXELS;
    if (p1 <= p0) return;

    memcpy(&o->overlay->px[(size_t)p0 * 3u],
           &src->px[(size_t)p0 * 3u],
           (size_t)(p1 - p0) * 3u);

    memset(&o->dono[p0], (uint8_t)tarefa, (size_t)(p1 - p0));
    o->escritas[tarefa] += (p1 - p0);

    if (o->com_blend) {
        for (long long p = p0; p < p1; p++) {
            size_t i = (size_t)p * 3u;
            o->bsum[i + 0] += src->px[i + 0];
            o->bsum[i + 1] += src->px[i + 1];
            o->bsum[i + 2] += src->px[i + 2];
            o->bcnt[p]++;
        }
    }
}

void FinalizarOverlay(Overlay *o, int alg, int rt)
{
    char nome_img[64], nome_blend[64];
    const char *sufixo = rt ? "_rt" : "";

    if (!o->overlay)
        return;

    snprintf(nome_img, sizeof(nome_img), "output_%s_overlay%s.bmp",
             SiglaAlg(alg), sufixo);
    snprintf(nome_blend, sizeof(nome_blend), "output_%s_blend%s.bmp",
             SiglaAlg(alg), sufixo);

    o->nao_escritos = 0;
    memset(o->dono_final, 0, sizeof(o->dono_final));
    for (long long p = 0; p < PIXELS; p++) {
        uint8_t d = o->dono[p];
        if (d == 0xFF)
            o->nao_escritos++;
        else if (d < NTAREFAS)
            o->dono_final[d]++;
    }

    if (o->com_blend) {
        for (long long p = 0; p < PIXELS; p++) {
            size_t i = (size_t)p * 3u;
            uint32_t n = o->bcnt[p];
            if (n) {
                o->blend->px[i + 0] = (uint8_t)(o->bsum[i + 0] / n);
                o->blend->px[i + 1] = (uint8_t)(o->bsum[i + 1] / n);
                o->blend->px[i + 2] = (uint8_t)(o->bsum[i + 2] / n);
            } else {
                o->blend->px[i + 0] = 0;
                o->blend->px[i + 1] = 0;
                o->blend->px[i + 2] = 0;
            }
        }
    }

    if (o->com_labels) {
        DesenharTexto(o->overlay, 16, 16,
                      alg == ALG_RM ? "RM" : "DM", 4, 255, 255, 255);
        if (o->blend)
            DesenharTexto(o->blend, 16, 16,
                          alg == ALG_RM ? "RM" : "DM", 4, 255, 255, 255);
    }

    if (bmp_escrever(nome_img, o->overlay) != 0)
        fprintf(stderr, "erro ao gravar '%s'\n", nome_img);
    else
        printf("  imagem overlay gravada: %s\n", nome_img);

    if (o->com_blend) {
        if (bmp_escrever(nome_blend, o->blend) != 0)
            fprintf(stderr, "erro ao gravar '%s'\n", nome_blend);
        else
            printf("  imagem blend gravada:   %s\n", nome_blend);
    }
}

void ResumoOverlay(Overlay *o, FILE *log, int rt)
{
    const char *titulo = rt ? "OVERLAY RT (todos os jobs, last-writer-wins)"
                            : "OVERLAY (todos os jobs, last-writer-wins)";

    if (!o->overlay)
        return;

    fprintf(log, "\n---- %s ----\n", titulo);
    fprintf(log, "%-7s %16s %16s\n", "Tarefa", "escritas", "pixels_finais");
    for (int i = 0; i < NTAREFAS; i++)
        fprintf(log, "%-7s %16lld %16lld\n",
                TAREFAS[i].nome, o->escritas[i], o->dono_final[i]);
    fprintf(log, "pixels nunca escritos: %lld de %lld\n",
            o->nao_escritos, PIXELS);

    printf("\n  %s\n", titulo);
    printf("  %-7s %16s %16s\n", "Tarefa", "escritas", "pixels_finais");
    for (int i = 0; i < NTAREFAS; i++)
        printf("  %-7s %16lld %16lld\n",
               TAREFAS[i].nome, o->escritas[i], o->dono_final[i]);
    printf("  pixels nunca escritos: %lld de %lld\n", o->nao_escritos, PIXELS);
}

void CalcularPrioridades(int alg, int prio[NTAREFAS])
{
    int ord[NTAREFAS];

    for (int i = 0; i < NTAREFAS; i++)
        ord[i] = i;

    for (int a = 1; a < NTAREFAS; a++) {
        int x = ord[a];
        int ka = (alg == ALG_RM) ? TAREFAS[x].T : TAREFAS[x].D;
        int b = a - 1;
        while (b >= 0) {
            int kb = (alg == ALG_RM) ? TAREFAS[ord[b]].T : TAREFAS[ord[b]].D;
            if (kb > ka) {
                ord[b + 1] = ord[b];
                b--;
            } else {
                break;
            }
        }
        ord[b + 1] = x;
    }

    for (int r = 0; r < NTAREFAS; r++)
        prio[ord[r]] = r;
}
