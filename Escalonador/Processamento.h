#ifndef PROCESSAMENTO_H
#define PROCESSAMENTO_H

#include "Parametros.h"

unsigned long ChecksumPixels(const Imagem *src, long long p0, long long p1);
void RenderizarCelula(Imagem *dst, int tarefa, long long p0, long long p1,
                      const Imagem *src);
void FinalizarImagem(Imagem *im, int alg, const int perdeuJob0[NTAREFAS]);

void CriarOverlay(Overlay *o, int comBlend, int comLabels);
void LiberarOverlay(Overlay *o);
void EscreverOverlay(Overlay *o, const Imagem *src, int tarefa,
                     long long p0, long long p1);
void FinalizarOverlay(Overlay *o, int alg, int rt);
void ResumoOverlay(Overlay *o, FILE *log, int rt);

void CalcularPrioridades(int alg, int prio[NTAREFAS]);

#endif
