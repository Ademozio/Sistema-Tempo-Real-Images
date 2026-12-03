#define _GNU_SOURCE
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <signal.h>
#include <sched.h>
#include "TempoReal.h"

volatile sig_atomic_t rt_parar;
struct timespec rt_t0;
Imagem *rt_saida;
FILE *rt_log;
const Imagem *rt_src[NTAREFAS];
long long rt_horizonte;
long long rt_limite_liberacao;
int rt_prio[NTAREFAS];
pthread_mutex_t rt_mtx;
static pthread_mutex_t rt_log_mtx = PTHREAD_MUTEX_INITIALIZER;

int rt_overlay_on, rt_blend_on, rt_labels_on;
Overlay rt_ov;

RtReg rt_reg[NTAREFAS];

long long DiferencaNs(struct timespec a, struct timespec b)
{
    return (long long)(a.tv_sec - b.tv_sec) * 1000000000LL +
           (long long)(a.tv_nsec - b.tv_nsec);
}

struct timespec AdicionarNs(struct timespec base, long long ns)
{
    struct timespec r = base;
    r.tv_sec += (time_t)(ns / 1000000000LL);
    r.tv_nsec += (long)(ns % 1000000000LL);
    if (r.tv_nsec >= 1000000000L) {
        r.tv_nsec -= 1000000000L;
        r.tv_sec++;
    }
    return r;
}

long long AgoraNs(void)
{
    struct timespec n;
    clock_gettime(CLOCK_MONOTONIC, &n);
    return DiferencaNs(n, rt_t0);
}

void DormirAte(long long unidade)
{
    struct timespec alvo = AdicionarNs(rt_t0, unidade * TICK_NS);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &alvo, NULL) == EINTR)
        ;
}

void GastarCpu(struct timespec cpu0, long long alvoNs)
{
    struct timespec c;

    for (;;) {
        for (volatile long i = 0; i < 20000; i++)
            ;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c);
        if (DiferencaNs(c, cpu0) >= alvoNs)
            break;
    }
}

void LogRt(const char *fmt, ...)
{
    va_list ap;
    pthread_mutex_lock(&rt_log_mtx);
    va_start(ap, fmt);
    vfprintf(rt_log, fmt, ap);
    va_end(ap);
    fflush(rt_log);
    pthread_mutex_unlock(&rt_log_mtx);
}

void *Watchdog(void *arg)
{
    (void)arg;

    while (!rt_parar) {
        struct timespec s = { 0, 200000 };
        nanosleep(&s, NULL);

        long long agora = AgoraNs();

        pthread_mutex_lock(&rt_mtx);
        for (int i = 0; i < NTAREFAS; i++) {
            RtReg *r = &rt_reg[i];
            if (r->ativo && !r->perdido && r->exec < r->C &&
                agora >= r->deadline * TICK_NS) {
                r->perdido = 1;
                pthread_mutex_unlock(&rt_mtx);
                LogRt("[t=%5lld] MISS    %s  deadline=%lld  exec=%d/%d  -> ABORTADO\n",
                      AgoraNs() / TICK_NS, TAREFAS[i].nome, r->deadline, r->exec, r->C);
                pthread_mutex_lock(&rt_mtx);
            }
        }
        pthread_mutex_unlock(&rt_mtx);
    }
    return NULL;
}

void *TarefaRt(void *arg)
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
        LogRt("[setup ] %s: politica=%s prioridade=%d cpu=%d\n",
              ta->nome,
              policy == SCHED_FIFO ? "SCHED_FIFO" :
              policy == SCHED_RR ? "SCHED_RR" : "SCHED_OTHER",
              sp.sched_priority, sched_getcpu());

    for (long long k = 0; k * ta->T < rt_limite_liberacao && !rt_parar; k++) {
        long long rel = k * ta->T;

        DormirAte(rel);

        long long agora = AgoraNs();
        long long jit = agora - rel * TICK_NS;
        if (jit > c->atrasoMaxNs)
            c->atrasoMaxNs = jit;

        pthread_mutex_lock(&rt_mtx);
        rt_reg[i].ativo = 1;
        rt_reg[i].exec = 0;
        rt_reg[i].C = ta->C;
        rt_reg[i].liberacao = rel;
        rt_reg[i].deadline = rel + ta->D;
        rt_reg[i].perdido = 0;
        pthread_mutex_unlock(&rt_mtx);

        LogRt("[t=%5lld] RELEASE %s job#%lld  deadline=%lld\n",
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
                RenderizarCelula(rt_saida, i, p0, p1, rt_src[i]);

            EscreverOverlay(&rt_ov, rt_src[i], i, p0, p1);

            (void)ChecksumPixels(rt_src[i], p0, p1);

            GastarCpu(cpu0, TICK_NS);

            pthread_mutex_lock(&rt_mtx);
            rt_reg[i].exec++;
            if (rt_reg[i].exec == ta->C)
                rt_reg[i].ativo = 0;
            pthread_mutex_unlock(&rt_mtx);
        }

        long long fim = AgoraNs();

        pthread_mutex_lock(&rt_mtx);
        abortado = rt_reg[i].perdido || rt_reg[i].exec < ta->C;
        long long pixels = (long long)rt_reg[i].exec * PIXELS / ta->C;
        pthread_mutex_unlock(&rt_mtx);

        if (k == 0) {
            c->job0Ok = !abortado;
            c->job0Pixels = pixels;
        }

        if (abortado)
            LogRt("[t=%5lld] ABORT   %s job#%lld  pixels=%lld/%lld\n",
                  fim / TICK_NS, ta->nome, k, pixels, PIXELS);
        else
            LogRt("[t=%5lld] DONE    %s job#%lld  resposta=%.1f unidades  pixels=%lld\n",
                  fim / TICK_NS, ta->nome, k,
                  (double)(fim - rel * TICK_NS) / (double)TICK_NS, pixels);
    }

    return NULL;
}
