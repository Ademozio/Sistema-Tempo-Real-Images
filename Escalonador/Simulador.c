#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include "Simulador.h"

void LogEvento(Sim *s, long long t, const char *fmt, ...)
{
    va_list ap;
    fprintf(s->log, "[t=%5lld] ", t);
    va_start(ap, fmt);
    vfprintf(s->log, fmt, ap);
    va_end(ap);
    fputc('\n', s->log);
}

void FlushIntervalo(Sim *s, int job, long long a, long long b)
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

int MelhorJob(Sim *s, int a, int b)
{
    int pa = s->prio[s->jobs[a].tarefa];
    int pb = s->prio[s->jobs[b].tarefa];

    if (pa != pb)
        return pa < pb;
    if (s->jobs[a].liberacao != s->jobs[b].liberacao)
        return s->jobs[a].liberacao < s->jobs[b].liberacao;
    return s->jobs[a].indice < s->jobs[b].indice;
}

void CriarJobs(Sim *s)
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

void ExecutarSimulacao(Sim *s)
{
    s->cur_job = -1;
    s->cur_start = 0;

    for (long long t = 0; t < s->t_fim; t++) {

        for (int j = 0; j < s->njobs; j++) {
            Job *jb = &s->jobs[j];
            if (jb->estado == JOB_FUTURO && jb->liberacao == t) {
                jb->estado = JOB_PRONTO;
                LogEvento(s, t, "RELEASE %s job#%d  C=%d  deadline=%lld",
                          TAREFAS[jb->tarefa].nome, jb->indice, jb->C, jb->deadline);
            }
        }

        for (int j = 0; j < s->njobs; j++) {
            Job *jb = &s->jobs[j];
            if (jb->estado == JOB_PRONTO && jb->deadline <= t) {
                jb->estado = JOB_PERDIDO;
                jb->miss_em = t;
                s->perdidos[jb->tarefa]++;
                if (jb->indice == 0)
                    s->pixels_job0[jb->tarefa] = jb->pixels;
                LogEvento(s, t,
                          "MISS    %s job#%d  deadline=%lld  exec=%d/%d  pixels=%lld  -> ABORTADO",
                          TAREFAS[jb->tarefa].nome, jb->indice, jb->deadline,
                          jb->exec, jb->C, jb->pixels);
            }
        }

        int best = -1;
        for (int j = 0; j < s->njobs; j++)
            if (s->jobs[j].estado == JOB_PRONTO)
                if (best < 0 || MelhorJob(s, j, best))
                    best = j;

        if (best != s->cur_job) {
            if (s->cur_job >= 0) {
                FlushIntervalo(s, s->cur_job, s->cur_start, t);
                if (s->jobs[s->cur_job].estado == JOB_PRONTO)
                    s->preempcoes++;
            }
            s->cur_job = best;
            s->cur_start = t;
        }

        s->escala[t] = (best >= 0) ? s->jobs[best].tarefa : -1;

        if (best >= 0) {
            Job *jb = &s->jobs[best];
            long long p0 = (long long)jb->exec * PIXELS / jb->C;
            long long p1 = (long long)(jb->exec + 1) * PIXELS / jb->C;

            if (jb->exec == 0)
                jb->inicio = t;

            if (jb->indice == 0 && s->saida)
                RenderizarCelula(s->saida, jb->tarefa, p0, p1, s->src[jb->tarefa]);

            EscreverOverlay(&s->ov, s->src[jb->tarefa], jb->tarefa, p0, p1);

            jb->checksum ^= ChecksumPixels(s->src[jb->tarefa], p0, p1);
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

                LogEvento(s, t + 1,
                          "DONE    %s job#%d  resposta=%lld  deadline=%lld  pixels=%lld  checksum=%08lx",
                          TAREFAS[jb->tarefa].nome, jb->indice, resp, jb->deadline,
                          jb->pixels, jb->checksum);

                FlushIntervalo(s, best, s->cur_start, t + 1);
                s->cur_job = -1;
            }
        }
    }

    if (s->cur_job >= 0)
        FlushIntervalo(s, s->cur_job, s->cur_start, s->t_fim);
}

void ImprimirRta(int alg, int prio[NTAREFAS], FILE *f, FILE *console)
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
