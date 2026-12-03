#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <unistd.h>
#include <sys/mman.h>
#include <errno.h>
#include "TempoReal.h"

static int CriarThreadRt(RtCtx *c)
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

    rc = pthread_create(&c->th, &at, TarefaRt, c);

    if (rc != 0) {
        fprintf(stderr,
                "AVISO: pthread_create SCHED_FIFO falhou (%s).\n"
                "       Rode:  sudo setcap cap_sys_nice+ep ./escalonador\n"
                "       Caindo para SCHED_OTHER (a escala nao sera' fiel).\n",
                strerror(rc));
        pthread_attr_destroy(&at);
        pthread_attr_init(&at);
        pthread_attr_setstacksize(&at, 1u << 20);
        rc = pthread_create(&c->th, &at, TarefaRt, c);
    }

    pthread_attr_destroy(&at);
    return rc;
}

void RodarTempoReal(int alg)
{
    RtCtx ctx[NTAREFAS];
    pthread_t watchdog;
    char nome_log[64], nome_img[64];
    cpu_set_t set;
    struct timespec agora;

    memset(ctx, 0, sizeof(ctx));
    memset(rt_reg, 0, sizeof(rt_reg));

    if (rt_overlay_on) {
        rt_limite_liberacao = HIPERPERIODO;
        rt_horizonte = HIPERPERIODO + TAREFAS[4].D;
    } else {
        rt_limite_liberacao = 130;
        rt_horizonte = 130;
    }
    CalcularPrioridades(alg, rt_prio);

    snprintf(nome_log, sizeof(nome_log), "log_%s_rt.txt", SiglaAlg(alg));
    snprintf(nome_img, sizeof(nome_img), "output_%s_rt.bmp", SiglaAlg(alg));

    rt_log = fopen(nome_log, "w");
    if (!rt_log) {
        fprintf(stderr, "erro: nao foi possivel criar '%s'\n", nome_log);
        return;
    }

    mlockall(MCL_CURRENT | MCL_FUTURE);

    CPU_ZERO(&set);
    CPU_SET(1, &set);
    sched_setaffinity(0, sizeof(set), &set);

    rt_saida = (Imagem *)malloc(sizeof(Imagem));
    imagem_alocar(rt_saida, LARGURA, ALTURA, 20, 20, 24);

    if (rt_overlay_on)
        CriarOverlay(&rt_ov, rt_blend_on, rt_labels_on);

    for (int i = 0; i < NTAREFAS; i++)
        rt_src[i] = &g_src[i];

    pthread_mutexattr_t ma;
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_setprotocol(&ma, PTHREAD_PRIO_INHERIT);
    pthread_mutex_init(&rt_mtx, &ma);
    pthread_mutexattr_destroy(&ma);

    fprintf(rt_log, "================================================================\n");
    fprintf(rt_log, " %s  --  execucao em TEMPO REAL\n", NomeAlg(alg));
    fprintf(rt_log, " pthreads + SCHED_FIFO + clock_nanosleep(CLOCK_MONOTONIC)\n");
    fprintf(rt_log, " 1 unidade = %d ms | janela = %lld unidades\n", TICK_MS, rt_horizonte);
    fprintf(rt_log, "================================================================\n\n");

    printf("\n================================================================\n");
    printf(" MODO TEMPO REAL -- %s\n", NomeAlg(alg));
    printf(" janela = %lld unidades (%lld ms)\n", rt_horizonte, rt_horizonte * TICK_MS);
    printf("================================================================\n");

    rt_parar = 0;

    clock_gettime(CLOCK_MONOTONIC, &agora);
    rt_t0 = AdicionarNs(agora, 300000000LL);

    if (pthread_create(&watchdog, NULL, Watchdog, NULL) != 0)
        fprintf(stderr, "aviso: watchdog nao criado\n");

    for (int i = 0; i < NTAREFAS; i++) {
        ctx[i].i = i;
        ctx[i].rtprio = 80 - rt_prio[i];
        ctx[i].job0Ok = 0;
        if (CriarThreadRt(&ctx[i]) != 0) {
            fprintf(stderr, "erro: nao foi possivel criar thread da %s\n", TAREFAS[i].nome);
            rt_parar = 1;
        }
    }

    DormirAte(rt_horizonte);
    rt_parar = 1;

    for (int i = 0; i < NTAREFAS; i++)
        pthread_join(ctx[i].th, NULL);
    pthread_join(watchdog, NULL);

    int perdeuJob0[NTAREFAS];
    for (int i = 0; i < NTAREFAS; i++)
        perdeuJob0[i] = ctx[i].job0Ok ? 0 : 1;

    FinalizarImagem(rt_saida, alg, perdeuJob0);

    if (bmp_escrever(nome_img, rt_saida) != 0)
        fprintf(stderr, "erro ao gravar '%s'\n", nome_img);
    else
        printf("  imagem gravada: %s\n", nome_img);

    FinalizarOverlay(&rt_ov, alg, 1);
    ResumoOverlay(&rt_ov, rt_log, 1);

    printf("\n  %-7s %-10s %-14s %-12s\n", "Tarefa", "job0", "atraso_max", "pixels_job0");
    for (int i = 0; i < NTAREFAS; i++) {
        printf("  %-7s %-10s %8.3f ms    %lld\n",
               TAREFAS[i].nome,
               ctx[i].job0Ok ? "OK" : "PERDIDO",
               (double)ctx[i].atrasoMaxNs / 1e6,
               ctx[i].job0Pixels);
        fprintf(rt_log, "\nRESUMO %s: job0=%s atraso_max=%.3f ms pixels_job0=%lld\n",
                TAREFAS[i].nome, ctx[i].job0Ok ? "OK" : "PERDIDO",
                (double)ctx[i].atrasoMaxNs / 1e6, ctx[i].job0Pixels);
    }

    printf("  log: %s\n", nome_log);

    LiberarOverlay(&rt_ov);

    imagem_liberar(rt_saida);
    free(rt_saida);
    fclose(rt_log);
    pthread_mutex_destroy(&rt_mtx);
}
