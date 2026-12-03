/* bmp.h - leitura/escrita de imagens BMP 24 bits sem compressao.
 *
 * Internamente a imagem e' guardada em RGB, 3 bytes por pixel,
 * com a linha 0 no topo (top-down), independente da orientacao
 * usada no arquivo .bmp.
 */
#ifndef BMP_H
#define BMP_H

#include <stdint.h>

typedef struct {
    int w;          /* largura em pixels  */
    int h;          /* altura  em pixels  */
    uint8_t *px;    /* w*h*3 bytes, RGB, top-down */
} Imagem;

/* Aloca a imagem (w x h) e preenche com a cor (r,g,b). Retorna 0 em sucesso. */
int  imagem_alocar(Imagem *img, int w, int h, uint8_t r, uint8_t g, uint8_t b);
void imagem_liberar(Imagem *img);

/* Le um .bmp 24bpp sem compressao. Retorna 0 em sucesso, <0 em erro. */
int bmp_ler(const char *caminho, Imagem *img);

/* Grava um .bmp 24bpp sem compressao. Retorna 0 em sucesso, <0 em erro. */
int bmp_escrever(const char *caminho, const Imagem *img);

#endif
