#ifndef TEMPOREAL_H
#define TEMPOREAL_H

#include <pthread.h>
#include <signal.h>
#include <time.h>
#include "Parametros.h"
#include "Processamento.h"

typedef struct {
    int ativo, exec, C, perdido;
    long long liberacao, deadline;
} RtReg;

typedef struct {
    int i, rtprio;
    pthread_t th;
    long long atrasoMaxNs;
    int job0Ok;
    long long job0Pixels;
} RtCtx;

extern volatile sig_atomic_t rt_parar;
extern struct timespec rt_t0;
extern Imagem *rt_saida;
extern FILE *rt_log;
extern const Imagem *rt_src[NTAREFAS];
extern long long rt_horizonte;
extern long long rt_limite_liberacao;
extern int rt_prio[NTAREFAS];
extern pthread_mutex_t rt_mtx;
extern int rt_overlay_on, rt_blend_on, rt_labels_on;
extern Overlay rt_ov;
extern RtReg rt_reg[NTAREFAS];

void RodarTempoReal(int alg);
void *Watchdog(void *arg);
void *TarefaRt(void *arg);

struct timespec AdicionarNs(struct timespec base, long long ns);
long long AgoraNs(void);
void DormirAte(long long unidade);
void GastarCpu(struct timespec cpu0, long long alvoNs);
void LogRt(const char *fmt, ...);

#endif
