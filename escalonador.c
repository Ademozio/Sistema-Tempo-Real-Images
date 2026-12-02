/* ============================================================================
 *  escalonador.c
 *
 *  Trabalho de Sistemas de Tempo Real
 *  Escalonamento por prioridade fixa, preemptivo:
 *      - Rate Monotonic  (RM)  -> prioridade pelo menor periodo
 *      - Deadline Monotonic (DM) -> prioridade pelo menor deadline
 *
 *  5 tarefas, cada uma processa uma imagem 1024x768 (786432 pixels).
 *  Cada tarefa escreve o resultado em uma celula da imagem combinada.
 *
 *  Dois motores de execucao:
 *    1) simulador deterministico (tempo inteiro, exato) -> gera imagens/logs
 *    2) modo tempo real (pthreads + SCHED_FIFO + clock_nanosleep +
 *       CLOCK_MONOTONIC) -> executa a mesma escala no kernel PREEMPT_RT
 *
 *  Compilacao:  make      (ou: gcc -O2 -Wall -Wextra -std=gnu11 -pthread \
 *                                  -o escalonador escalonador.c bmp.c -lm)
 * ==========================================================================*/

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

#include "bmp.h"

/* ----------------------------------------------------------------------------
 *  Parametros do trabalho
 * --------------------------------------------------------------------------*/
#define NTAREFAS       5
#define LARGURA        1024
#define ALTURA         768
#define PIXELS         ((long long)LARGURA * ALTURA)   /* 786432 */
#define HIPERPERIODO   1800                            /* lcm(50,40,30,45,20) */
#define TICK_MS        10                              /* 1 unidade = 10 ms   */
#define TICK_NS        ((long long)TICK_MS * 1000000LL)

#define ALG_RM 0
#define ALG_DM 1

typedef struct {
    const char *nome;
    const char *arquivo;
    int T;   /* periodo   */
    int C;   /* computacao (unidades de CPU) */
    int D;   /* deadline relativo */
} Tarefa;

static const Tarefa TAREFAS[NTAREFAS] = {
    { "TASK1", "imagens/image1.bmp", 50, 2,  90 },
    { "TASK2", "imagens/image2.bmp", 40, 3,  95 },
    { "TASK3", "imagens/image3.bmp", 30, 7, 100 },
    { "TASK4", "imagens/image4.bmp", 45, 8, 115 },
    { "TASK5", "imagens/image5.bmp", 20, 9, 125 },
};

/* Celulas da imagem combinada (1024x768). 3 tarefas em cima, 2 embaixo. */
typedef struct { int x0, y0, w, h; } Celula;

static const Celula CELULAS[NTAREFAS] = {
    {   0,   0, 341, 384 },   /* TASK1 */
    { 341,   0, 341, 384 },   /* TASK2 */
    { 682,   0, 342, 384 },   /* TASK3 */
    {   0, 384, 512, 384 },   /* TASK4 */
    { 512, 384, 512, 384 },   /* TASK5 */
};

/* Cores usadas nos graficos / bordas */
static const uint8_t CORES[NTAREFAS][3] = {
    { 0x4e, 0x79, 0xa7 },
    { 0xf2, 0x8e, 0x2b },
    { 0xe1, 0x57, 0x59 },
    { 0x76, 0xb7, 0xb2 },
    { 0x59, 0xa1, 0x4f },
};

static Imagem g_src[NTAREFAS];      /* imagens de entrada (carregadas 1x) */

/* Opcoes de linha de comando (modo overlay). */
static int g_overlay;   /* gera output_<alg>_overlay.bmp            */
static int g_blend;     /* gera output_<alg>_blend.bmp  (media)     */
static int g_labels;    /* rotulo RM/DM no canto do overlay         */

static const char *nome_alg(int alg)
{
    return (alg == ALG_RM) ? "RM (Rate Monotonic)" : "DM (Deadline Monotonic)";
}

static const char *sigla_alg(int alg)
{
    return (alg == ALG_RM) ? "rm" : "dm";
}

/* ----------------------------------------------------------------------------
 *  Fonte 5x7 minima (apenas os caracteres usados nos rotulos)
 * --------------------------------------------------------------------------*/
static int glifo(char c, uint8_t out[7])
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

static void put_px(Imagem *im, int x, int y, uint8_t r, uint8_t g, uint8_t b)
{
    if (x < 0 || y < 0 || x >= im->w || y >= im->h)
        return;
    size_t i = ((size_t)y * (size_t)im->w + (size_t)x) * 3u;
    im->px[i + 0] = r;
    im->px[i + 1] = g;
    im->px[i + 2] = b;
}

static void desenhar_texto(Imagem *im, int x, int y, const char *txt, int esc,
                           uint8_t r, uint8_t g, uint8_t b)
{
    int cx = x;

    /* sombra */
    for (const char *p = txt; *p; p++) {
        uint8_t gl[7];
        if (glifo(*p, gl)) {
            for (int row = 0; row < 7; row++)
                for (int col = 0; col < 5; col++)
                    if (gl[row] & (1 << (4 - col)))
                        for (int dy = 0; dy < esc; dy++)
                            for (int dx = 0; dx < esc; dx++)
                                put_px(im, cx + col * esc + dx + 1,
                                       y + row * esc + dy + 1, 0, 0, 0);
        }
        cx += 6 * esc;
    }
    cx = x;
    for (const char *p = txt; *p; p++) {
        uint8_t gl[7];
        if (glifo(*p, gl)) {
            for (int row = 0; row < 7; row++)
                for (int col = 0; col < 5; col++)
                    if (gl[row] & (1 << (4 - col)))
                        for (int dy = 0; dy < esc; dy++)
                            for (int dx = 0; dx < esc; dx++)
                                put_px(im, cx + col * esc + dx,
                                       y + row * esc + dy, r, g, b);
        }
        cx += 6 * esc;
    }
}

/* ----------------------------------------------------------------------------
 *  Processamento dos pixels
 * --------------------------------------------------------------------------*/

/* Copia os pixels [p0,p1) da imagem da tarefa para a celula correspondente
 * da imagem combinada.  O pixel p (ordem raster da imagem de origem) e'
 * mapeado proporcionalmente dentro da celula, de modo que o preenchimento
 * avanca de cima para baixo conforme a tarefa executa. */
static void render_celula(Imagem *dst, int tarefa, long long p0, long long p1,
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

/* Soma de verificacao: prova que os pixels foram realmente lidos. */
static unsigned long checksum_pixels(const Imagem *src, long long p0, long long p1)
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

/* Desenha borda + rotulo "TN" (ou "TN!" em vermelho se o job 0 falhou). */
static void finalizar_imagem(Imagem *im, int alg, const int perdeu_job0[NTAREFAS])
{
    (void)alg;

    for (int i = 0; i < NTAREFAS; i++) {
        const Celula *c = &CELULAS[i];
        uint8_t r = CORES[i][0], g = CORES[i][1], b = CORES[i][2];

        for (int t = 0; t < 2; t++) {
            for (int x = c->x0; x < c->x0 + c->w; x++) {
                put_px(im, x, c->y0 + t, r, g, b);
                put_px(im, x, c->y0 + c->h - 1 - t, r, g, b);
            }
            for (int y = c->y0; y < c->y0 + c->h; y++) {
                put_px(im, c->x0 + t, y, r, g, b);
                put_px(im, c->x0 + c->w - 1 - t, y, r, g, b);
            }
        }

        char rot[8];
        snprintf(rot, sizeof(rot), "T%d%s", i + 1, perdeu_job0[i] ? "!" : "");

        int tx = c->x0 + 10;
        int ty = c->y0 + 10;
        /* faixa escura atras do rotulo */
        for (int y = ty - 4; y < ty + 7 * 3 + 4; y++)
            for (int x = tx - 4; x < tx + (int)strlen(rot) * 18 + 4; x++)
                put_px(im, x, y, 10, 10, 12);

        if (perdeu_job0[i])
            desenhar_texto(im, tx, ty, rot, 3, 255, 70, 70);
        else
            desenhar_texto(im, tx, ty, rot, 3, 240, 240, 240);
    }
}

/* ----------------------------------------------------------------------------
 *  Prioridades
 * --------------------------------------------------------------------------*/
static void calcular_prioridades(int alg, int prio[NTAREFAS])
{
    int ord[NTAREFAS];

    for (int i = 0; i < NTAREFAS; i++)
        ord[i] = i;

    /* ordenacao por insercao, crescente pela chave (T para RM, D para DM) */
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
        prio[ord[r]] = r;      /* 0 = prioridade mais alta */
}

/* ----------------------------------------------------------------------------
 *  Simulador deterministico
 * --------------------------------------------------------------------------*/
enum { JOB_FUTURO = 0, JOB_PRONTO, JOB_CONCLUIDO, JOB_PERDIDO };

#define MAXJOBS        400
#define MAXINTERVALOS  8000

typedef struct {
    int tarefa, indice;
    long long liberacao, deadline;
    int C, exec;
    long long pixels;
    long long inicio, fim, miss_em;
    int estado;
    unsigned long checksum;
} Job;

typedef struct {
    long long t0, t1;
    int tarefa, job;
} Intervalo;

typedef struct {
    int alg;
    int prio[NTAREFAS];
    Job jobs[MAXJOBS];
    int njobs;
    Imagem *saida;
    const Imagem *src[NTAREFAS];
    FILE *log;
    long long t_fim;

    Intervalo iv[MAXINTERVALOS];
    int niv;
    int *escala;              /* tarefa executando em cada instante, -1=ocioso */

    int cur_job;
    long long cur_start;
    int preempcoes;
    long long ocupado;

    int ok[NTAREFAS];
    int perdidos[NTAREFAS];
    long long resp_max[NTAREFAS];
    long long resp_min[NTAREFAS];
    long long pixels_job0[NTAREFAS];

    /* overlay (todos os jobs escrevem no mesmo canvas) */
    Imagem *overlay;
    Imagem *blend;
    uint8_t *dono;            /* dono final de cada pixel (0xFF = ninguem) */
    uint32_t *bsum;           /* soma R,G,B por pixel (blend)             */
    uint32_t *bcnt;           /* quantas escritas cada pixel recebeu      */
    long long escritas[NTAREFAS];
    long long dono_final[NTAREFAS];
    long long nao_escritos;
} Sim;

/* ----------------------------------------------------------------------------
 *  Overlay: todas as tarefas escrevem no MESMO canvas 1024x768, nas mesmas
 *  coordenadas da imagem de origem.  Last-writer-wins (sem blending, sem lock).
 *  Cada job escreve apenas o prefixo [0,pixels) que realmente processou; um
 *  job abortado no deadline simplesmente para de escrever.
 * --------------------------------------------------------------------------*/
static void overlay_write(Sim *s, int tarefa, long long p0, long long p1)
{
    const Imagem *src = s->src[tarefa];

    if (p0 < 0) p0 = 0;
    if (p1 > PIXELS) p1 = PIXELS;
    if (p1 <= p0) return;

    /* mesma coordenada: copia contigua */
    memcpy(&s->overlay->px[(size_t)p0 * 3u],
           &src->px[(size_t)p0 * 3u],
           (size_t)(p1 - p0) * 3u);

    memset(&s->dono[p0], (uint8_t)tarefa, (size_t)(p1 - p0));
    s->escritas[tarefa] += (p1 - p0);

    if (s->blend) {
        for (long long p = p0; p < p1; p++) {
            size_t i = (size_t)p * 3u;
            s->bsum[i + 0] += src->px[i + 0];
            s->bsum[i + 1] += src->px[i + 1];
            s->bsum[i + 2] += src->px[i + 2];
            s->bcnt[p]++;
        }
    }
}

/* Grava o overlay e (opcionalmente) o blend; calcula dono final dos pixels. */
static void finalizar_overlay(Sim *s, int alg)
{
    char nome_img[64], nome_blend[64];

    if (!s->overlay)
        return;

    snprintf(nome_img, sizeof(nome_img), "output_%s_overlay.bmp", sigla_alg(alg));
    snprintf(nome_blend, sizeof(nome_blend), "output_%s_blend.bmp", sigla_alg(alg));

    s->nao_escritos = 0;
    memset(s->dono_final, 0, sizeof(s->dono_final));
    for (long long p = 0; p < PIXELS; p++) {
        uint8_t d = s->dono[p];
        if (d == 0xFF)
            s->nao_escritos++;
        else if (d < NTAREFAS)
            s->dono_final[d]++;
    }

    if (s->blend) {
        for (long long p = 0; p < PIXELS; p++) {
            size_t i = (size_t)p * 3u;
            uint32_t n = s->bcnt[p];
            if (n) {
                s->blend->px[i + 0] = (uint8_t)(s->bsum[i + 0] / n);
                s->blend->px[i + 1] = (uint8_t)(s->bsum[i + 1] / n);
                s->blend->px[i + 2] = (uint8_t)(s->bsum[i + 2] / n);
            } else {
                s->blend->px[i + 0] = 0;
                s->blend->px[i + 1] = 0;
                s->blend->px[i + 2] = 0;
            }
        }
    }

    if (g_labels) {
        desenhar_texto(s->overlay, 16, 16,
                       alg == ALG_RM ? "RM" : "DM", 4, 255, 255, 255);
        if (s->blend)
            desenhar_texto(s->blend, 16, 16,
                           alg == ALG_RM ? "RM" : "DM", 4, 255, 255, 255);
    }

    if (bmp_escrever(nome_img, s->overlay) != 0)
        fprintf(stderr, "erro ao gravar '%s'\n", nome_img);
    else
        printf("  imagem overlay gravada: %s\n", nome_img);

    if (s->blend) {
        if (bmp_escrever(nome_blend, s->blend) != 0)
            fprintf(stderr, "erro ao gravar '%s'\n", nome_blend);
        else
            printf("  imagem blend gravada:   %s\n", nome_blend);
    }
}

static void overlay_resumo(Sim *s)
{
    FILE *f = s->log;

    if (!s->overlay)
        return;

    fprintf(f, "\n---- OVERLAY (todos os jobs, last-writer-wins) ----\n");
    fprintf(f, "%-7s %16s %16s\n", "Tarefa", "escritas", "pixels_finais");
    for (int i = 0; i < NTAREFAS; i++)
        fprintf(f, "%-7s %16lld %16lld\n",
                TAREFAS[i].nome, s->escritas[i], s->dono_final[i]);
    fprintf(f, "pixels nunca escritos: %lld de %lld\n",
            s->nao_escritos, PIXELS);

    printf("\n  OVERLAY (todos os jobs, last-writer-wins)\n");
    printf("  %-7s %16s %16s\n", "Tarefa", "escritas", "pixels_finais");
    for (int i = 0; i < NTAREFAS; i++)
        printf("  %-7s %16lld %16lld\n",
               TAREFAS[i].nome, s->escritas[i], s->dono_final[i]);
    printf("  pixels nunca escritos: %lld de %lld\n", s->nao_escritos, PIXELS);
}

static void log_ev(Sim *s, long long t, const char *fmt, ...)
{
    va_list ap;
    fprintf(s->log, "[t=%5lld] ", t);
    va_start(ap, fmt);
    vfprintf(s->log, fmt, ap);
    va_end(ap);
    fputc('\n', s->log);
}

static void flush_intervalo(Sim *s, int job, long long a, long long b)
{
    if (job < 0 || b <= a)
        return;

    Job *jb = &s->jobs[job];

    if (s->niv < MAXINTERVALOS) {
        s->iv[s->niv].t0 = a;
        s->iv[s->niv].t1 = b;
        s->iv[s->niv].tarefa = jb->tarefa;
        s->iv[s->niv].job = jb->indice;
        s->niv++;
    }

    fprintf(s->log, "[t=%5lld..%-5lld] RUN     %s job#%d  (prio %d)  %lld unidade(s)\n",
            a, b, TAREFAS[jb->tarefa].nome, jb->indice,
            s->prio[jb->tarefa], b - a);
}

static int melhor(Sim *s, int a, int b)
{
    int pa = s->prio[s->jobs[a].tarefa];
    int pb = s->prio[s->jobs[b].tarefa];

    if (pa != pb)
        return pa < pb;
    if (s->jobs[a].liberacao != s->jobs[b].liberacao)
        return s->jobs[a].liberacao < s->jobs[b].liberacao;
    return s->jobs[a].indice < s->jobs[b].indice;
}

static void sim_criar_jobs(Sim *s)
{
    s->njobs = 0;

    for (int i = 0; i < NTAREFAS; i++) {
        for (long long k = 0; k * TAREFAS[i].T < HIPERPERIODO; k++) {
            Job *jb = &s->jobs[s->njobs++];
            memset(jb, 0, sizeof(*jb));
            jb->tarefa = i;
            jb->indice = (int)k;
            jb->liberacao = k * TAREFAS[i].T;
            jb->deadline = jb->liberacao + TAREFAS[i].D;
            jb->C = TAREFAS[i].C;
            jb->estado = JOB_FUTURO;
            jb->inicio = -1;
            jb->fim = -1;
            jb->miss_em = -1;
        }
    }
}

static void sim_executar(Sim *s)
{
    s->cur_job = -1;
    s->cur_start = 0;

    for (long long t = 0; t < s->t_fim; t++) {

        /* 1) liberacoes */
        for (int j = 0; j < s->njobs; j++) {
            Job *jb = &s->jobs[j];
            if (jb->estado == JOB_FUTURO && jb->liberacao == t) {
                jb->estado = JOB_PRONTO;
                log_ev(s, t, "RELEASE %s job#%d  C=%d  deadline=%lld",
                       TAREFAS[jb->tarefa].nome, jb->indice, jb->C, jb->deadline);
            }
        }

        /* 2) verificacao de deadline: quem nao terminou ate' o deadline e' perdido */
        for (int j = 0; j < s->njobs; j++) {
            Job *jb = &s->jobs[j];
            if (jb->estado == JOB_PRONTO && jb->deadline <= t) {
                jb->estado = JOB_PERDIDO;
                jb->miss_em = t;
                s->perdidos[jb->tarefa]++;
                if (jb->indice == 0)
                    s->pixels_job0[jb->tarefa] = jb->pixels;
                log_ev(s, t,
                       "MISS    %s job#%d  deadline=%lld  exec=%d/%d  pixels=%lld  -> ABORTADO",
                       TAREFAS[jb->tarefa].nome, jb->indice, jb->deadline,
                       jb->exec, jb->C, jb->pixels);
            }
        }

        /* 3) selecao da tarefa de maior prioridade pronta */
        int best = -1;
        for (int j = 0; j < s->njobs; j++)
            if (s->jobs[j].estado == JOB_PRONTO)
                if (best < 0 || melhor(s, j, best))
                    best = j;

        if (best != s->cur_job) {
            if (s->cur_job >= 0) {
                flush_intervalo(s, s->cur_job, s->cur_start, t);
                if (s->jobs[s->cur_job].estado == JOB_PRONTO)
                    s->preempcoes++;
            }
            s->cur_job = best;
            s->cur_start = t;
        }

        s->escala[t] = (best >= 0) ? s->jobs[best].tarefa : -1;

        /* 4) executa uma unidade de tempo */
        if (best >= 0) {
            Job *jb = &s->jobs[best];
            long long p0 = (long long)jb->exec * PIXELS / jb->C;
            long long p1 = (long long)(jb->exec + 1) * PIXELS / jb->C;

            if (jb->exec == 0)
                jb->inicio = t;

            if (jb->indice == 0 && s->saida)
                render_celula(s->saida, jb->tarefa, p0, p1, s->src[jb->tarefa]);

            if (s->overlay)
                overlay_write(s, jb->tarefa, p0, p1);

            jb->checksum ^= checksum_pixels(s->src[jb->tarefa], p0, p1);
            jb->pixels = p1;
            jb->exec++;
            s->ocupado++;

            if (jb->exec == jb->C) {
                jb->estado = JOB_CONCLUIDO;
                jb->fim = t + 1;

                long long resp = jb->fim - jb->liberacao;
                s->ok[jb->tarefa]++;
                if (resp > s->resp_max[jb->tarefa]) s->resp_max[jb->tarefa] = resp;
                if (resp < s->resp_min[jb->tarefa]) s->resp_min[jb->tarefa] = resp;
                if (jb->indice == 0) s->pixels_job0[jb->tarefa] = jb->pixels;

                log_ev(s, t + 1,
                       "DONE    %s job#%d  resposta=%lld  deadline=%lld  pixels=%lld  checksum=%08lx",
                       TAREFAS[jb->tarefa].nome, jb->indice, resp, jb->deadline,
                       jb->pixels, jb->checksum);

                flush_intervalo(s, best, s->cur_start, t + 1);
                s->cur_job = -1;
            }
        }
    }

    if (s->cur_job >= 0)
        flush_intervalo(s, s->cur_job, s->cur_start, s->t_fim);
}

/* ----------------------------------------------------------------------------
 *  Analise de tempo de resposta (RTA / Tindell) para deadline > periodo
 * --------------------------------------------------------------------------*/
static void imprimir_rta(int alg, int prio[NTAREFAS], FILE *f, FILE *console)
{
    int ord[NTAREFAS];
    (void)alg;

    for (int i = 0; i < NTAREFAS; i++)
        ord[prio[i]] = i;

    fprintf(f, "\n---- Analise de Tempo de Resposta (RTA, Tindell) ----\n");
    fprintf(f, "%-7s %4s %6s %6s %8s %10s %8s\n",
            "Tarefa", "prio", "T", "C", "D", "R_max", "situacao");

    for (int r = 0; r < NTAREFAS; r++) {
        int i = ord[r];
        long long q = 0, Rmax = 0;
        int ok = 1;

        for (;;) {
            long long w = (long long)(q + 1) * TAREFAS[i].C;
            long long nw;
            int iter = 0;

            do {
                nw = (long long)(q + 1) * TAREFAS[i].C;
                for (int j = 0; j < NTAREFAS; j++) {
                    if (prio[j] < prio[i]) {
                        long long n = (w + TAREFAS[j].T - 1) / TAREFAS[j].T;
                        nw += n * TAREFAS[j].C;
                    }
                }
                if (nw == w)
                    break;
                w = nw;
            } while (++iter < 100000);

            long long R = w - q * TAREFAS[i].T;
            if (R > Rmax) Rmax = R;
            if (R > TAREFAS[i].D) ok = 0;

            if (w <= (long long)(q + 1) * TAREFAS[i].T)
                break;
            if (++q > 1000)
                break;
        }

        fprintf(f, "%-7s %4d %6d %6d %8d %10lld %8s\n",
                TAREFAS[i].nome, prio[i], TAREFAS[i].T, TAREFAS[i].C,
                TAREFAS[i].D, Rmax, ok ? "OK" : "FALHA");
        fprintf(console, "  %-7s prio=%d  R_max=%-6lld D=%-4d %s\n",
                TAREFAS[i].nome, prio[i], Rmax, TAREFAS[i].D,
                ok ? "OK" : "<-- NAO ESCALONAVEL");
    }
}

/* ----------------------------------------------------------------------------
 *  Linha do tempo (texto e SVG)
 * --------------------------------------------------------------------------*/
static void sim_timeline_txt(Sim *s, const char *caminho)
{
    FILE *f = fopen(caminho, "w");
    int W = 200;
    char *linha;

    if (!f) {
        fprintf(stderr, "aviso: nao foi possivel criar '%s'\n", caminho);
        return;
    }

    if (W > (int)s->t_fim)
        W = (int)s->t_fim;

    linha = (char *)malloc((size_t)W);

    fprintf(f, "Linha do tempo - %s\n", nome_alg(s->alg));
    fprintf(f, "1 caractere = 1 unidade = %d ms; 'X' = deadline perdido\n\n", TICK_MS);

    fprintf(f, "%12s", "");
    for (int d = 0; d < W; d += 10)
        fprintf(f, "%-10d", d / 10);
    fprintf(f, "\n%12s", "");
    for (int d = 0; d < W; d++)
        fprintf(f, "%d", d % 10);
    fprintf(f, "\n");

    for (int i = 0; i < NTAREFAS; i++) {
        for (int t = 0; t < W; t++)
            linha[t] = (s->escala[t] == i) ? (char)('1' + i) : '.';

        for (int j = 0; j < s->njobs; j++) {
            Job *jb = &s->jobs[j];
            if (jb->tarefa == i && jb->estado == JOB_PERDIDO &&
                jb->miss_em >= 0 && jb->miss_em < W)
                linha[jb->miss_em] = 'X';
        }

        fprintf(f, "%-7s[p%d] ", TAREFAS[i].nome, s->prio[i]);
        for (int t = 0; t < W; t++)
            fputc(linha[t], f);
        fputc('\n', f);
    }

    fprintf(f, "\nLegenda: 1..5 = TASK1..TASK5 executando, '.' = CPU ociosa, X = deadline perdido\n");
    free(linha);
    fclose(f);
}

static void sim_timeline_svg(Sim *s, const char *caminho)
{
    FILE *f = fopen(caminho, "w");
    const int ml = 78, mr = 24, mt = 46, mb = 46;
    const int lane = 46;
    int W = (int)s->t_fim;
    int larg = ml + W + mr;
    int alt = mt + NTAREFAS * lane + mb;

    if (!f) {
        fprintf(stderr, "aviso: nao foi possivel criar '%s'\n", caminho);
        return;
    }

    fprintf(f, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n");
    fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" height=\"%d\" "
               "font-family=\"DejaVu Sans, Arial, sans-serif\">\n", larg, alt);
    fprintf(f, "<rect width=\"100%%\" height=\"100%%\" fill=\"#0f1115\"/>\n");
    fprintf(f, "<text x=\"%d\" y=\"26\" fill=\"#e8e8ea\" font-size=\"16\" font-weight=\"bold\">"
               "%s &#8212; hiperperiodo = %d unidades (1 unidade = %d ms)</text>\n",
            ml, nome_alg(s->alg), HIPERPERIODO, TICK_MS);

    /* faixas */
    for (int i = 0; i < NTAREFAS; i++) {
        int y = mt + i * lane;
        fprintf(f, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"%s\" opacity=\"0.10\"/>\n",
                ml, y + 4, W, lane - 8, (i % 2) ? "#20242c" : "#181b21");
        fprintf(f, "<text x=\"%d\" y=\"%d\" fill=\"#%02x%02x%02x\" font-size=\"13\" "
                   "text-anchor=\"end\" font-weight=\"bold\">%s</text>\n",
                ml - 10, y + lane / 2 + 5, CORES[i][0], CORES[i][1], CORES[i][2],
                TAREFAS[i].nome);
        fprintf(f, "<text x=\"%d\" y=\"%d\" fill=\"#8a8f98\" font-size=\"10\" "
                   "text-anchor=\"end\">prio %d</text>\n",
                ml - 10, y + lane / 2 + 18, s->prio[i]);
    }

    /* eixo */
    for (int t = 0; t <= W; t += 100) {
        int x = ml + t;
        fprintf(f, "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"#2a2f38\" stroke-width=\"1\"/>\n",
                x, mt, x, mt + NTAREFAS * lane);
        fprintf(f, "<text x=\"%d\" y=\"%d\" fill=\"#7c828c\" font-size=\"10\" text-anchor=\"middle\">%d</text>\n",
                x, mt + NTAREFAS * lane + 16, t);
    }

    /* intervalos de execucao */
    for (int k = 0; k < s->niv; k++) {
        Intervalo *iv = &s->iv[k];
        int i = iv->tarefa;
        int x = ml + (int)iv->t0;
        int w = (int)(iv->t1 - iv->t0);
        int y = mt + i * lane + 10;
        if (w < 1) w = 1;
        fprintf(f, "<rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" fill=\"#%02x%02x%02x\" rx=\"1\"/>\n",
                x, y, w, lane - 20, CORES[i][0], CORES[i][1], CORES[i][2]);
    }

    /* marcas de deadline perdido */
    for (int j = 0; j < s->njobs; j++) {
        Job *jb = &s->jobs[j];
        if (jb->estado == JOB_PERDIDO && jb->miss_em >= 0) {
            int x = ml + (int)jb->miss_em;
            int y = mt + jb->tarefa * lane;
            fprintf(f, "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"#ff3b30\" stroke-width=\"2\"/>\n",
                    x, y + 4, x, y + lane - 4);
            fprintf(f, "<text x=\"%d\" y=\"%d\" fill=\"#ff3b30\" font-size=\"11\" text-anchor=\"middle\">X</text>\n",
                    x, y + lane - 8);
        }
    }

    fprintf(f, "</svg>\n");
    fclose(f);
}

/* ----------------------------------------------------------------------------
 *  Relatorio final de uma execucao simulada
 * --------------------------------------------------------------------------*/
static void sim_resumo(Sim *s)
{
    FILE *f = s->log;

    fprintf(f, "\n================ RESUMO ================\n");
    fprintf(f, "%-7s %5s %5s %6s %9s %9s %12s\n",
            "Tarefa", "jobs", "ok", "perd", "resp_min", "resp_max", "pixels_job0");
    for (int i = 0; i < NTAREFAS; i++) {
        int jobs = (HIPERPERIODO + TAREFAS[i].T - 1) / TAREFAS[i].T;
        fprintf(f, "%-7s %5d %5d %6d %9lld %9lld %12lld\n",
                TAREFAS[i].nome, jobs, s->ok[i], s->perdidos[i],
                s->ok[i] ? s->resp_min[i] : -1,
                s->ok[i] ? s->resp_max[i] : -1,
                s->pixels_job0[i]);
    }

    long long ocup_hp = 0, pixels_tot = 0;
    for (long long t = 0; t < HIPERPERIODO && t < s->t_fim; t++)
        if (s->escala[t] >= 0)
            ocup_hp++;
    for (int j = 0; j < s->njobs; j++)
        pixels_tot += s->jobs[j].pixels;

    fprintf(f, "\nPreempcoes: %d\n", s->preempcoes);
    fprintf(f, "CPU ocupada no hiperperiodo: %lld/%d unidades (%.2f%%)\n",
            ocup_hp, HIPERPERIODO, 100.0 * (double)ocup_hp / (double)HIPERPERIODO);
    fprintf(f, "CPU ocupada na janela total: %lld/%lld unidades (%.2f%%)\n",
            s->ocupado, s->t_fim, 100.0 * (double)s->ocupado / (double)s->t_fim);
    fprintf(f, "Pixels processados (todos os jobs, inclusive parciais): %lld\n", pixels_tot);
    fprintf(f, "========================================\n");

    /* console */
    printf("\n  %-7s %5s %5s %6s %9s %9s\n", "Tarefa", "jobs", "ok", "perd", "resp_min", "resp_max");
    for (int i = 0; i < NTAREFAS; i++) {
        int jobs = (HIPERPERIODO + TAREFAS[i].T - 1) / TAREFAS[i].T;
        printf("  %-7s %5d %5d %6d %9lld %9lld\n",
               TAREFAS[i].nome, jobs, s->ok[i], s->perdidos[i],
               s->ok[i] ? s->resp_min[i] : -1,
               s->ok[i] ? s->resp_max[i] : -1);
    }
    printf("  preempcoes=%d  ocupacao_no_hiperperiodo=%.2f%%\n",
           s->preempcoes, 100.0 * (double)ocup_hp / (double)HIPERPERIODO);

    if (s->perdidos[0] + s->perdidos[1] + s->perdidos[2] + s->perdidos[3] + s->perdidos[4]) {
        printf("  deadlines perdidos:\n");
        for (int j = 0; j < s->njobs; j++) {
            Job *jb = &s->jobs[j];
            if (jb->estado == JOB_PERDIDO)
                printf("    t=%-5lld %s job#%-3d deadline=%-5lld exec=%d/%d\n",
                       jb->miss_em, TAREFAS[jb->tarefa].nome, jb->indice,
                       jb->deadline, jb->exec, jb->C);
        }
    }
}

/* ----------------------------------------------------------------------------
 *  Execucao de uma simulacao completa (RM ou DM)
 * --------------------------------------------------------------------------*/
static void rodar_simulacao(int alg)
{
    Sim s;
    char nome_log[64], nome_img[64], nome_tl[64], nome_svg[64];
    double U = 0.0;
    int perdeu_job0[NTAREFAS];

    memset(&s, 0, sizeof(s));
    s.alg = alg;

    calcular_prioridades(alg, s.prio);

    snprintf(nome_log, sizeof(nome_log), "log_%s.txt", sigla_alg(alg));
    snprintf(nome_img, sizeof(nome_img), "output_%s.bmp", sigla_alg(alg));
    snprintf(nome_tl,  sizeof(nome_tl),  "timeline_%s.txt", sigla_alg(alg));
    snprintf(nome_svg, sizeof(nome_svg), "timeline_%s.svg", sigla_alg(alg));

    s.log = fopen(nome_log, "w");
    if (!s.log) {
        fprintf(stderr, "erro: nao foi possivel criar '%s'\n", nome_log);
        return;
    }

    for (int i = 0; i < NTAREFAS; i++) {
        s.src[i] = &g_src[i];
        s.resp_min[i] = LLONG_MAX;
        U += (double)TAREFAS[i].C / (double)TAREFAS[i].T;
    }

    s.t_fim = HIPERPERIODO + TAREFAS[4].D;   /* cobre o ultimo deadline */
    s.escala = (int *)malloc((size_t)s.t_fim * sizeof(int));
    s.saida = (Imagem *)malloc(sizeof(Imagem));
    imagem_alocar(s.saida, LARGURA, ALTURA, 20, 20, 24);

    if (g_overlay) {
        s.overlay = (Imagem *)malloc(sizeof(Imagem));
        imagem_alocar(s.overlay, LARGURA, ALTURA, 0, 0, 0);
        s.dono = (uint8_t *)malloc((size_t)PIXELS);
        memset(s.dono, 0xFF, (size_t)PIXELS);
        if (g_blend) {
            s.blend = (Imagem *)malloc(sizeof(Imagem));
            imagem_alocar(s.blend, LARGURA, ALTURA, 0, 0, 0);
            s.bsum = (uint32_t *)calloc((size_t)PIXELS * 3u, sizeof(uint32_t));
            s.bcnt = (uint32_t *)calloc((size_t)PIXELS, sizeof(uint32_t));
        }
    }

    sim_criar_jobs(&s);

    /* cabecalho do log */
    fprintf(s.log, "================================================================\n");
    fprintf(s.log, " %s\n", nome_alg(alg));
    fprintf(s.log, " 1 unidade de tempo = %d ms | hiperperiodo = %d unidades\n",
            TICK_MS, HIPERPERIODO);
    fprintf(s.log, " Utilizacao U = %.4f | limite RM (n=5) = 0.7435\n", U);
    fprintf(s.log, " Prioridades (0 = mais alta):");
    for (int r = 0; r < NTAREFAS; r++)
        for (int i = 0; i < NTAREFAS; i++)
            if (s.prio[i] == r)
                fprintf(s.log, " %s=%d", TAREFAS[i].nome, r);
    fprintf(s.log, "\n================================================================\n\n");

    printf("\n================================================================\n");
    printf(" %s\n", nome_alg(alg));
    printf(" U=%.4f  hiperperiodo=%d  (1 unidade = %d ms)\n",
           U, HIPERPERIODO, TICK_MS);
    printf("================================================================\n");

    imprimir_rta(alg, s.prio, s.log, stdout);

    sim_executar(&s);

    /* imagem: apenas o job #0 de cada tarefa escreve (instante critico) */
    for (int i = 0; i < NTAREFAS; i++) {
        perdeu_job0[i] = 1;
        for (int j = 0; j < s.njobs; j++)
            if (s.jobs[j].tarefa == i && s.jobs[j].indice == 0 &&
                s.jobs[j].estado == JOB_CONCLUIDO)
                perdeu_job0[i] = 0;
    }

    finalizar_imagem(s.saida, alg, perdeu_job0);

    if (bmp_escrever(nome_img, s.saida) != 0)
        fprintf(stderr, "erro ao gravar '%s'\n", nome_img);
    else
        printf("\n  imagem gravada: %s\n", nome_img);

    finalizar_overlay(&s, alg);

    sim_resumo(&s);
    overlay_resumo(&s);
    sim_timeline_txt(&s, nome_tl);
    sim_timeline_svg(&s, nome_svg);

    printf("  log: %s | timeline: %s / %s\n", nome_log, nome_tl, nome_svg);

    if (s.overlay) {
        imagem_liberar(s.overlay);
        free(s.overlay);
        free(s.dono);
    }
    if (s.blend) {
        imagem_liberar(s.blend);
        free(s.blend);
        free(s.bsum);
        free(s.bcnt);
    }
    imagem_liberar(s.saida);
    free(s.saida);
    free(s.escala);
    fclose(s.log);
}

/* ============================================================================
 *  MODO TEMPO REAL  (pthreads + SCHED_FIFO + clock_nanosleep + CLOCK_MONOTONIC)
 *
 *  Cada tarefa e' uma thread com prioridade fixa SCHED_FIFO derivada de RM/DM.
 *  Cada unidade de computacao consome exatamente TICK_NS de tempo de CPU
 *  (medido com CLOCK_THREAD_CPUTIME_ID) e processa PIXELS/C pixels.
 *  As liberacoes periodicas usam clock_nanosleep absoluto em CLOCK_MONOTONIC.
 *  Um thread "watchdog" detecta deadline perdido no instante exato.
 * ==========================================================================*/

static volatile sig_atomic_t rt_parar;
static struct timespec rt_t0;
static Imagem *rt_saida;
static FILE *rt_log;
static const Imagem *rt_src[NTAREFAS];
static long long rt_horizonte;
static long long rt_limite_liberacao;   /* ultima liberacao permitida */
static int rt_prio[NTAREFAS];
static pthread_mutex_t rt_mtx;
static pthread_mutex_t rt_log_mtx = PTHREAD_MUTEX_INITIALIZER;

/* overlay no modo tempo real (todos os jobs escrevem no mesmo canvas) */
static int rt_overlay_on, rt_blend_on, rt_labels_on;
static Imagem *rt_overlay;
static Imagem *rt_blend;
static uint8_t *rt_dono;
static uint32_t *rt_bsum;
static uint32_t *rt_bcnt;
static long long rt_escritas[NTAREFAS];

typedef struct {
    int ativo, exec, C, perdido;
    long long liberacao, deadline;
} RtReg;

static RtReg rt_reg[NTAREFAS];

static long long ns_diff(struct timespec a, struct timespec b)
{
    return (long long)(a.tv_sec - b.tv_sec) * 1000000000LL +
           (long long)(a.tv_nsec - b.tv_nsec);
}

static struct timespec ns_add(struct timespec base, long long ns)
{
    struct timespec r = base;
    r.tv_sec  += (time_t)(ns / 1000000000LL);
    r.tv_nsec += (long)(ns % 1000000000LL);
    if (r.tv_nsec >= 1000000000L) {
        r.tv_nsec -= 1000000000L;
        r.tv_sec++;
    }
    return r;
}

static long long rt_agora_ns(void)
{
    struct timespec n;
    clock_gettime(CLOCK_MONOTONIC, &n);
    return ns_diff(n, rt_t0);
}

static void rt_dormir_ate(long long unidade)
{
    struct timespec alvo = ns_add(rt_t0, unidade * TICK_NS);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &alvo, NULL) == EINTR)
        ;
}

/* Consome tempo de CPU ate' (cpu0 + alvo_ns), com poucas chamadas de sistema. */
static void rt_gastar_cpu(struct timespec cpu0, long long alvo_ns)
{
    struct timespec c;

    for (;;) {
        for (volatile long i = 0; i < 20000; i++)
            ;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c);
        if (ns_diff(c, cpu0) >= alvo_ns)
            break;
    }
}

static void rt_logf(const char *fmt, ...)
{
    va_list ap;
    pthread_mutex_lock(&rt_log_mtx);
    va_start(ap, fmt);
    vfprintf(rt_log, fmt, ap);
    va_end(ap);
    fflush(rt_log);
    pthread_mutex_unlock(&rt_log_mtx);
}

/* Escrita no overlay em tempo real: last-writer-wins, sem lock.
 * As threads rodam no mesmo CPU (afinidade), entao a ordem das escritas
 * acompanha a ordem real de execucao.  O blend usa incrementos simples
 * (sem atomics) para caber no orcamento de 10 ms por unidade; uma escrita
 * perdida ocasional nao altera o resultado visual. */
static void rt_overlay_write(int tarefa, long long p0, long long p1)
{
    const Imagem *src = rt_src[tarefa];

    if (p0 < 0) p0 = 0;
    if (p1 > PIXELS) p1 = PIXELS;
    if (p1 <= p0) return;

    memcpy(&rt_overlay->px[(size_t)p0 * 3u],
           &src->px[(size_t)p0 * 3u],
           (size_t)(p1 - p0) * 3u);

    memset(&rt_dono[p0], (uint8_t)tarefa, (size_t)(p1 - p0));
    rt_escritas[tarefa] += (p1 - p0);

    if (rt_blend_on) {
        for (long long p = p0; p < p1; p++) {
            size_t i = (size_t)p * 3u;
            rt_bsum[i + 0] += src->px[i + 0];
            rt_bsum[i + 1] += src->px[i + 1];
            rt_bsum[i + 2] += src->px[i + 2];
            rt_bcnt[p]++;
        }
    }
}

typedef struct {
    int i;
    int rtprio;
    pthread_t th;
    long long atraso_max_ns;
    int job0_ok;
    long long job0_pixels;
} RtCtx;

static void *rt_watchdog(void *arg)
{
    (void)arg;

    while (!rt_parar) {
        struct timespec s = { 0, 200000 };   /* 0.2 ms */
        nanosleep(&s, NULL);

        long long agora = rt_agora_ns();

        pthread_mutex_lock(&rt_mtx);
        for (int i = 0; i < NTAREFAS; i++) {
            RtReg *r = &rt_reg[i];
            if (r->ativo && !r->perdido && r->exec < r->C &&
                agora >= r->deadline * TICK_NS) {
                r->perdido = 1;
                pthread_mutex_unlock(&rt_mtx);
                rt_logf("[t=%5lld] MISS    %s  deadline=%lld  exec=%d/%d  -> ABORTADO\n",
                        agora / TICK_NS, TAREFAS[i].nome, r->deadline, r->exec, r->C);
                pthread_mutex_lock(&rt_mtx);
            }
        }
        pthread_mutex_unlock(&rt_mtx);
    }
    return NULL;
}

static void *rt_tarefa(void *arg)
{
    RtCtx *c = (RtCtx *)arg;
    int i = c->i;
    const Tarefa *ta = &TAREFAS[i];
    struct sched_param sp;
    int policy;
    cpu_set_t set;

    CPU_ZERO(&set);
    CPU_SET(0, &set);
    pthread_setaffinity_np(pthread_self(), sizeof(set), &set);

    if (pthread_getschedparam(pthread_self(), &policy, &sp) == 0)
        rt_logf("[setup ] %s: politica=%s prioridade=%d cpu=%d\n",
                ta->nome,
                policy == SCHED_FIFO ? "SCHED_FIFO" :
                policy == SCHED_RR ? "SCHED_RR" : "SCHED_OTHER",
                sp.sched_priority, sched_getcpu());

    for (long long k = 0; k * ta->T < rt_limite_liberacao && !rt_parar; k++) {
        long long rel = k * ta->T;

        rt_dormir_ate(rel);

        long long agora = rt_agora_ns();
        long long jit = agora - rel * TICK_NS;
        if (jit > c->atraso_max_ns)
            c->atraso_max_ns = jit;

        pthread_mutex_lock(&rt_mtx);
        rt_reg[i].ativo = 1;
        rt_reg[i].exec = 0;
        rt_reg[i].C = ta->C;
        rt_reg[i].liberacao = rel;
        rt_reg[i].deadline = rel + ta->D;
        rt_reg[i].perdido = 0;
        pthread_mutex_unlock(&rt_mtx);

        rt_logf("[t=%5lld] RELEASE %s job#%lld  deadline=%lld\n",
                rel, ta->nome, k, rel + ta->D);

        int u, abortado = 0;

        for (u = 0; u < ta->C && !rt_parar; u++) {
            pthread_mutex_lock(&rt_mtx);
            abortado = rt_reg[i].perdido;
            pthread_mutex_unlock(&rt_mtx);
            if (abortado)
                break;

            struct timespec cpu0;
            clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu0);

            long long p0 = (long long)u * PIXELS / ta->C;
            long long p1 = (long long)(u + 1) * PIXELS / ta->C;

            if (k == 0 && rt_saida)
                render_celula(rt_saida, i, p0, p1, rt_src[i]);

            if (rt_overlay_on)
                rt_overlay_write(i, p0, p1);

            (void)checksum_pixels(rt_src[i], p0, p1);

            /* consome exatamente TICK_NS de tempo de CPU */
            rt_gastar_cpu(cpu0, TICK_NS);

            pthread_mutex_lock(&rt_mtx);
            rt_reg[i].exec++;
            if (rt_reg[i].exec == ta->C)
                rt_reg[i].ativo = 0;
            pthread_mutex_unlock(&rt_mtx);
        }

        long long fim = rt_agora_ns();

        pthread_mutex_lock(&rt_mtx);
        abortado = rt_reg[i].perdido || rt_reg[i].exec < ta->C;
        long long pixels = (long long)rt_reg[i].exec * PIXELS / ta->C;
        pthread_mutex_unlock(&rt_mtx);

        if (k == 0) {
            c->job0_ok = !abortado;
            c->job0_pixels = pixels;
        }

        if (abortado)
            rt_logf("[t=%5lld] ABORT   %s job#%lld  pixels=%lld/%lld\n",
                    fim / TICK_NS, ta->nome, k, pixels, PIXELS);
        else
            rt_logf("[t=%5lld] DONE    %s job#%lld  resposta=%.1f unidades  pixels=%lld\n",
                    fim / TICK_NS, ta->nome, k,
                    (double)(fim - rel * TICK_NS) / (double)TICK_NS, pixels);
    }

    return NULL;
}

static int criar_thread_rt(RtCtx *c)
{
    pthread_attr_t at;
    struct sched_param sp;
    int rc;

    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 1u << 20);
    pthread_attr_setinheritsched(&at, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&at, SCHED_FIFO);
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = c->rtprio;
    pthread_attr_setschedparam(&at, &sp);

    rc = pthread_create(&c->th, &at, rt_tarefa, c);

    if (rc != 0) {
        fprintf(stderr,
                "AVISO: pthread_create SCHED_FIFO falhou (%s).\n"
                "       Rode:  sudo setcap cap_sys_nice+ep ./escalonador\n"
                "       Caindo para SCHED_OTHER (a escala nao sera' fiel).\n",
                strerror(rc));
        pthread_attr_destroy(&at);
        pthread_attr_init(&at);
        pthread_attr_setstacksize(&at, 1u << 20);
        rc = pthread_create(&c->th, &at, rt_tarefa, c);
    }

    pthread_attr_destroy(&at);
    return rc;
}

static void finalizar_overlay_rt(int alg)
{
    char nome_img[64], nome_blend[64];
    long long dono_final[NTAREFAS] = { 0 };
    long long nao = 0;

    if (!rt_overlay_on)
        return;

    snprintf(nome_img, sizeof(nome_img), "output_%s_overlay_rt.bmp", sigla_alg(alg));
    snprintf(nome_blend, sizeof(nome_blend), "output_%s_blend_rt.bmp", sigla_alg(alg));

    for (long long p = 0; p < PIXELS; p++) {
        uint8_t d = rt_dono[p];
        if (d == 0xFF)
            nao++;
        else if (d < NTAREFAS)
            dono_final[d]++;
    }

    if (rt_blend_on) {
        for (long long p = 0; p < PIXELS; p++) {
            size_t i = (size_t)p * 3u;
            uint32_t n = rt_bcnt[p];
            if (n) {
                rt_blend->px[i + 0] = (uint8_t)(rt_bsum[i + 0] / n);
                rt_blend->px[i + 1] = (uint8_t)(rt_bsum[i + 1] / n);
                rt_blend->px[i + 2] = (uint8_t)(rt_bsum[i + 2] / n);
            } else {
                rt_blend->px[i + 0] = 0;
                rt_blend->px[i + 1] = 0;
                rt_blend->px[i + 2] = 0;
            }
        }
    }

    if (rt_labels_on) {
        desenhar_texto(rt_overlay, 16, 16,
                       alg == ALG_RM ? "RM" : "DM", 4, 255, 255, 255);
        if (rt_blend)
            desenhar_texto(rt_blend, 16, 16,
                           alg == ALG_RM ? "RM" : "DM", 4, 255, 255, 255);
    }

    if (bmp_escrever(nome_img, rt_overlay) != 0)
        fprintf(stderr, "erro ao gravar '%s'\n", nome_img);
    else
        printf("  imagem overlay gravada: %s\n", nome_img);

    if (rt_blend_on) {
        if (bmp_escrever(nome_blend, rt_blend) != 0)
            fprintf(stderr, "erro ao gravar '%s'\n", nome_blend);
        else
            printf("  imagem blend gravada:   %s\n", nome_blend);
    }

    printf("\n  OVERLAY RT (todos os jobs, last-writer-wins)\n");
    printf("  %-7s %16s %16s\n", "Tarefa", "escritas", "pixels_finais");
    fprintf(rt_log, "\n---- OVERLAY RT (todos os jobs, last-writer-wins) ----\n");
    fprintf(rt_log, "%-7s %16s %16s\n", "Tarefa", "escritas", "pixels_finais");
    for (int i = 0; i < NTAREFAS; i++) {
        long long esc = rt_escritas[i];
        printf("  %-7s %16lld %16lld\n", TAREFAS[i].nome, esc, dono_final[i]);
        fprintf(rt_log, "%-7s %16lld %16lld\n", TAREFAS[i].nome, esc, dono_final[i]);
    }
    printf("  pixels nunca escritos: %lld de %lld\n", nao, PIXELS);
    fprintf(rt_log, "pixels nunca escritos: %lld de %lld\n", nao, PIXELS);
}

static void rodar_rt(int alg)
{
    RtCtx ctx[NTAREFAS];
    pthread_t watchdog;
    char nome_log[64], nome_img[64];
    cpu_set_t set;
    struct timespec agora;

    memset(ctx, 0, sizeof(ctx));
    memset(rt_reg, 0, sizeof(rt_reg));

    if (rt_overlay_on) {
        rt_limite_liberacao = HIPERPERIODO;              /* so jobs do hiperperiodo */
        rt_horizonte = HIPERPERIODO + TAREFAS[4].D;      /* espera o ultimo deadline */
    } else {
        rt_limite_liberacao = 130;
        rt_horizonte = 130;
    }
    calcular_prioridades(alg, rt_prio);

    snprintf(nome_log, sizeof(nome_log), "log_%s_rt.txt", sigla_alg(alg));
    snprintf(nome_img, sizeof(nome_img), "output_%s_rt.bmp", sigla_alg(alg));

    rt_log = fopen(nome_log, "w");
    if (!rt_log) {
        fprintf(stderr, "erro: nao foi possivel criar '%s'\n", nome_log);
        return;
    }

    mlockall(MCL_CURRENT | MCL_FUTURE);

    /* thread principal no CPU 1; threads de tempo real no CPU 0 (uniprocessador) */
    CPU_ZERO(&set);
    CPU_SET(1, &set);
    sched_setaffinity(0, sizeof(set), &set);

    rt_saida = (Imagem *)malloc(sizeof(Imagem));
    imagem_alocar(rt_saida, LARGURA, ALTURA, 20, 20, 24);

    if (rt_overlay_on) {
        rt_overlay = (Imagem *)malloc(sizeof(Imagem));
        imagem_alocar(rt_overlay, LARGURA, ALTURA, 0, 0, 0);
        rt_dono = (uint8_t *)malloc((size_t)PIXELS);
        memset(rt_dono, 0xFF, (size_t)PIXELS);
        if (rt_blend_on) {
            rt_blend = (Imagem *)malloc(sizeof(Imagem));
            imagem_alocar(rt_blend, LARGURA, ALTURA, 0, 0, 0);
            rt_bsum = (uint32_t *)calloc((size_t)PIXELS * 3u,
                                         sizeof(uint32_t));
            rt_bcnt = (uint32_t *)calloc((size_t)PIXELS,
                                         sizeof(uint32_t));
        }
        for (int i = 0; i < NTAREFAS; i++)
            rt_escritas[i] = 0;
    }

    for (int i = 0; i < NTAREFAS; i++)
        rt_src[i] = &g_src[i];

    pthread_mutexattr_t ma;
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_setprotocol(&ma, PTHREAD_PRIO_INHERIT);
    pthread_mutex_init(&rt_mtx, &ma);
    pthread_mutexattr_destroy(&ma);

    fprintf(rt_log, "================================================================\n");
    fprintf(rt_log, " %s  --  execucao em TEMPO REAL\n", nome_alg(alg));
    fprintf(rt_log, " pthreads + SCHED_FIFO + clock_nanosleep(CLOCK_MONOTONIC)\n");
    fprintf(rt_log, " 1 unidade = %d ms | janela = %lld unidades\n", TICK_MS, rt_horizonte);
    fprintf(rt_log, "================================================================\n\n");

    printf("\n================================================================\n");
    printf(" MODO TEMPO REAL -- %s\n", nome_alg(alg));
    printf(" janela = %lld unidades (%lld ms)\n", rt_horizonte, rt_horizonte * TICK_MS);
    printf("================================================================\n");

    rt_parar = 0;

    /* instante de referencia no futuro, para todas as threads ficarem prontas */
    clock_gettime(CLOCK_MONOTONIC, &agora);
    rt_t0 = ns_add(agora, 300000000LL);   /* +300 ms */

    if (pthread_create(&watchdog, NULL, rt_watchdog, NULL) != 0)
        fprintf(stderr, "aviso: watchdog nao criado\n");

    for (int i = 0; i < NTAREFAS; i++) {
        ctx[i].i = i;
        ctx[i].rtprio = 80 - rt_prio[i];
        ctx[i].job0_ok = 0;
        if (criar_thread_rt(&ctx[i]) != 0) {
            fprintf(stderr, "erro: nao foi possivel criar thread da %s\n", TAREFAS[i].nome);
            rt_parar = 1;
        }
    }

    /* espera ate' o fim da janela */
    rt_dormir_ate(rt_horizonte);
    rt_parar = 1;

    for (int i = 0; i < NTAREFAS; i++)
        pthread_join(ctx[i].th, NULL);
    pthread_join(watchdog, NULL);

    int perdeu_job0[NTAREFAS];
    for (int i = 0; i < NTAREFAS; i++)
        perdeu_job0[i] = ctx[i].job0_ok ? 0 : 1;

    finalizar_imagem(rt_saida, alg, perdeu_job0);

    if (bmp_escrever(nome_img, rt_saida) != 0)
        fprintf(stderr, "erro ao gravar '%s'\n", nome_img);
    else
        printf("  imagem gravada: %s\n", nome_img);

    finalizar_overlay_rt(alg);

    printf("\n  %-7s %-10s %-14s %-12s\n", "Tarefa", "job0", "atraso_max", "pixels_job0");
    for (int i = 0; i < NTAREFAS; i++) {
        printf("  %-7s %-10s %8.3f ms    %lld\n",
               TAREFAS[i].nome,
               ctx[i].job0_ok ? "OK" : "PERDIDO",
               (double)ctx[i].atraso_max_ns / 1e6,
               ctx[i].job0_pixels);
        fprintf(rt_log, "\nRESUMO %s: job0=%s atraso_max=%.3f ms pixels_job0=%lld\n",
                TAREFAS[i].nome, ctx[i].job0_ok ? "OK" : "PERDIDO",
                (double)ctx[i].atraso_max_ns / 1e6, ctx[i].job0_pixels);
    }

    printf("  log: %s\n", nome_log);

    if (rt_overlay) {
        imagem_liberar(rt_overlay);
        free(rt_overlay);
        free(rt_dono);
        rt_overlay = NULL;
        rt_dono = NULL;
    }
    if (rt_blend) {
        imagem_liberar(rt_blend);
        free(rt_blend);
        free(rt_bsum);
        free(rt_bcnt);
        rt_blend = NULL;
        rt_bsum = NULL;
        rt_bcnt = NULL;
    }

    imagem_liberar(rt_saida);
    free(rt_saida);
    fclose(rt_log);
    pthread_mutex_destroy(&rt_mtx);
}

/* ----------------------------------------------------------------------------
 *  main
 * --------------------------------------------------------------------------*/
static int carregar_imagens(void)
{
    for (int i = 0; i < NTAREFAS; i++) {
        if (bmp_ler(TAREFAS[i].arquivo, &g_src[i]) != 0) {
            fprintf(stderr, "erro ao ler '%s'\n", TAREFAS[i].arquivo);
            return -1;
        }
        if (g_src[i].w != LARGURA || g_src[i].h != ALTURA) {
            fprintf(stderr, "erro: '%s' tem %dx%d, esperado %dx%d\n",
                    TAREFAS[i].arquivo, g_src[i].w, g_src[i].h, LARGURA, ALTURA);
            return -1;
        }
    }
    return 0;
}

static void uso(const char *prog)
{
    printf("uso: %s [sim|rt] [rm|dm|ambos] [--overlay] [--blend] [--labels]\n", prog);
    printf("  sim        simulador deterministico (padrao)\n");
    printf("  rt         execucao em tempo real com pthreads/SCHED_FIFO\n");
    printf("  rm|dm|ambos  algoritmo(s) a executar (padrao: ambos)\n");
    printf("  --overlay  gera tambem output_<alg>_overlay.bmp: as 5 tarefas\n");
    printf("             escrevem no MESMO canvas 1024x768, nas mesmas\n");
    printf("             coordenadas da origem, usando TODOS os jobs do\n");
    printf("             hiperperiodo (last-writer-wins, sem blending)\n");
    printf("  --blend    gera tambem output_<alg>_blend.bmp: media dos\n");
    printf("             pixels de todas as tarefas que tocaram cada pixel\n");
    printf("  --labels   desenha o rotulo RM/DM no canto do overlay\n");
    printf("\nExemplos:\n");
    printf("  %s sim --overlay\n", prog);
    printf("  %s sim rm --overlay --blend\n", prog);
    printf("  %s rt dm --overlay\n", prog);
}

int main(int argc, char **argv)
{
    const char *modo = "sim";
    int algmask = 0;
    int tem_alg = 0;

    if (argc >= 2) {
        if (!strcmp(argv[1], "-h") || !strcmp(argv[1], "--help")) {
            uso(argv[0]);
            return 0;
        }
        modo = argv[1];
    }

    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "rm")) {
            algmask |= 1;
            tem_alg = 1;
        } else if (!strcmp(argv[i], "dm")) {
            algmask |= 2;
            tem_alg = 1;
        } else if (!strcmp(argv[i], "ambos")) {
            algmask |= 3;
            tem_alg = 1;
        } else if (!strcmp(argv[i], "--overlay")) {
            g_overlay = 1;
        } else if (!strcmp(argv[i], "--blend")) {
            g_blend = 1;
            g_overlay = 1;          /* blend precisa do caminho de overlay */
        } else if (!strcmp(argv[i], "--labels")) {
            g_labels = 1;
        } else {
            uso(argv[0]);
            return 1;
        }
    }

    if (!tem_alg)
        algmask = 3;

    rt_overlay_on = g_overlay;
    rt_blend_on = g_blend;
    rt_labels_on = g_labels;

    if (carregar_imagens() != 0)
        return 1;

    if (!strcmp(modo, "sim")) {
        if (algmask & 1) rodar_simulacao(ALG_RM);
        if (algmask & 2) rodar_simulacao(ALG_DM);
    } else if (!strcmp(modo, "rt")) {
        if (algmask & 1) rodar_rt(ALG_RM);
        if (algmask & 2) rodar_rt(ALG_DM);
    } else {
        uso(argv[0]);
        return 1;
    }

    for (int i = 0; i < NTAREFAS; i++)
        imagem_liberar(&g_src[i]);

    return 0;
}
