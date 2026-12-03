#include <stdlib.h>
#include <string.h>
#include "Timeline.h"

void TimelineTxt(Sim *s, const char *caminho)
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

    fprintf(f, "Linha do tempo - %s\n", NomeAlg(s->alg));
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

void TimelineSvg(Sim *s, const char *caminho)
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
            ml, NomeAlg(s->alg), HIPERPERIODO, TICK_MS);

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

    for (int t = 0; t <= W; t += 100) {
        int x = ml + t;
        fprintf(f, "<line x1=\"%d\" y1=\"%d\" x2=\"%d\" y2=\"%d\" stroke=\"#2a2f38\" stroke-width=\"1\"/>\n",
                x, mt, x, mt + NTAREFAS * lane);
        fprintf(f, "<text x=\"%d\" y=\"%d\" fill=\"#7c828c\" font-size=\"10\" text-anchor=\"middle\">%d</text>\n",
                x, mt + NTAREFAS * lane + 16, t);
    }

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

void ResumoSimulacao(Sim *s)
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
