#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "Parametros.h"
#include "Processamento.h"
#include "Simulador.h"
#include "Timeline.h"
#include "TempoReal.h"

static int CarregarImagens(void)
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

void RodarSimulacao(int alg)
{
    Sim s;
    char nome_log[64], nome_img[64], nome_tl[64], nome_svg[64];
    double U = 0.0;
    int perdeuJob0[NTAREFAS];

    memset(&s, 0, sizeof(s));
    s.alg = alg;

    CalcularPrioridades(alg, s.prio);

    snprintf(nome_log, sizeof(nome_log), "log_%s.txt", SiglaAlg(alg));
    snprintf(nome_img, sizeof(nome_img), "output_%s.bmp", SiglaAlg(alg));
    snprintf(nome_tl, sizeof(nome_tl), "timeline_%s.txt", SiglaAlg(alg));
    snprintf(nome_svg, sizeof(nome_svg), "timeline_%s.svg", SiglaAlg(alg));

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

    s.t_fim = HIPERPERIODO + TAREFAS[4].D;
    s.escala = (int *)malloc((size_t)s.t_fim * sizeof(int));
    s.saida = (Imagem *)malloc(sizeof(Imagem));
    imagem_alocar(s.saida, LARGURA, ALTURA, 20, 20, 24);

    if (g_overlay)
        CriarOverlay(&s.ov, g_blend, g_labels);

    CriarJobs(&s);

    fprintf(s.log, "================================================================\n");
    fprintf(s.log, " %s\n", NomeAlg(alg));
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
    printf(" %s\n", NomeAlg(alg));
    printf(" U=%.4f  hiperperiodo=%d  (1 unidade = %d ms)\n",
           U, HIPERPERIODO, TICK_MS);
    printf("================================================================\n");

    ImprimirRta(alg, s.prio, s.log, stdout);

    ExecutarSimulacao(&s);

    for (int i = 0; i < NTAREFAS; i++) {
        perdeuJob0[i] = 1;
        for (int j = 0; j < s.njobs; j++)
            if (s.jobs[j].tarefa == i && s.jobs[j].indice == 0 &&
                s.jobs[j].estado == JOB_CONCLUIDO)
                perdeuJob0[i] = 0;
    }

    FinalizarImagem(s.saida, alg, perdeuJob0);

    if (bmp_escrever(nome_img, s.saida) != 0)
        fprintf(stderr, "erro ao gravar '%s'\n", nome_img);
    else
        printf("\n  imagem gravada: %s\n", nome_img);

    FinalizarOverlay(&s.ov, alg, 0);

    ResumoSimulacao(&s);
    ResumoOverlay(&s.ov, s.log, 0);
    TimelineTxt(&s, nome_tl);
    TimelineSvg(&s, nome_svg);

    printf("  log: %s | timeline: %s / %s\n", nome_log, nome_tl, nome_svg);

    LiberarOverlay(&s.ov);
    imagem_liberar(s.saida);
    free(s.saida);
    free(s.escala);
    fclose(s.log);
}

static void Uso(const char *prog)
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
            Uso(argv[0]);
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
            g_overlay = 1;
        } else if (!strcmp(argv[i], "--labels")) {
            g_labels = 1;
        } else {
            Uso(argv[0]);
            return 1;
        }
    }

    if (!tem_alg)
        algmask = 3;

    rt_overlay_on = g_overlay;
    rt_blend_on = g_blend;
    rt_labels_on = g_labels;

    if (CarregarImagens() != 0)
        return 1;

    if (!strcmp(modo, "sim")) {
        if (algmask & 1) RodarSimulacao(ALG_RM);
        if (algmask & 2) RodarSimulacao(ALG_DM);
    } else if (!strcmp(modo, "rt")) {
        if (algmask & 1) RodarTempoReal(ALG_RM);
        if (algmask & 2) RodarTempoReal(ALG_DM);
    } else {
        Uso(argv[0]);
        return 1;
    }

    for (int i = 0; i < NTAREFAS; i++)
        imagem_liberar(&g_src[i]);

    return 0;
}
