#ifndef SIMULADOR_H
#define SIMULADOR_H

#include <stdio.h>
#include "Parametros.h"
#include "Processamento.h"

#define MAXJOBS 400
#define MAXINTERVALOS 8000

enum { JOB_FUTURO = 0, JOB_PRONTO, JOB_CONCLUIDO, JOB_PERDIDO };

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
    int *escala;

    int cur_job;
    long long cur_start;
    int preempcoes;
    long long ocupado;

    int ok[NTAREFAS];
    int perdidos[NTAREFAS];
    long long resp_max[NTAREFAS];
    long long resp_min[NTAREFAS];
    long long pixels_job0[NTAREFAS];

    Overlay ov;
} Sim;

void LogEvento(Sim *s, long long t, const char *fmt, ...);
void FlushIntervalo(Sim *s, int job, long long a, long long b);
int MelhorJob(Sim *s, int a, int b);
void CriarJobs(Sim *s);
void ExecutarSimulacao(Sim *s);
void ImprimirRta(int alg, int prio[NTAREFAS], FILE *f, FILE *console);

#endif
