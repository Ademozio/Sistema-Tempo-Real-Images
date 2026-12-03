/* bmp.c - implementacao minima de leitura/escrita BMP 24bpp (BI_RGB). */
#include "bmp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

int imagem_alocar(Imagem *img, int w, int h, uint8_t r, uint8_t g, uint8_t b)
{
    size_t n;

    if (!img || w <= 0 || h <= 0)
        return -1;

    n = (size_t)w * (size_t)h * 3u;
    img->px = (uint8_t *)malloc(n);
    if (!img->px)
        return -2;

    img->w = w;
    img->h = h;

    for (size_t i = 0; i < n; i += 3) {
        img->px[i + 0] = r;
        img->px[i + 1] = g;
        img->px[i + 2] = b;
    }
    return 0;
}

void imagem_liberar(Imagem *img)
{
    if (!img)
        return;
    free(img->px);
    img->px = NULL;
    img->w = img->h = 0;
}

int bmp_ler(const char *caminho, Imagem *img)
{
    FILE *f;
    uint8_t hdr[54];
    uint32_t off, hdr_size, comp;
    int32_t w, h;
    uint16_t bpp;
    int altura, topdown, stride, rowbytes, pad;
    uint8_t *linha;

    if (!caminho || !img)
        return -1;

    f = fopen(caminho, "rb");
    if (!f) {
        fprintf(stderr, "bmp_ler: nao foi possivel abrir '%s'\n", caminho);
        return -2;
    }

    if (fread(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
        fclose(f);
        fprintf(stderr, "bmp_ler: cabecalho incompleto em '%s'\n", caminho);
        return -3;
    }

    if (hdr[0] != 'B' || hdr[1] != 'M') {
        fclose(f);
        fprintf(stderr, "bmp_ler: '%s' nao e' um BMP\n", caminho);
        return -4;
    }

    off       = rd32(hdr + 10);
    hdr_size  = rd32(hdr + 14);
    w         = (int32_t)rd32(hdr + 18);
    h         = (int32_t)rd32(hdr + 22);
    bpp       = rd16(hdr + 28);
    comp      = rd32(hdr + 30);

    if (hdr_size < 40 || w <= 0 || h == 0 || bpp != 24 || comp != 0) {
        fclose(f);
        fprintf(stderr, "bmp_ler: '%s' nao e' 24bpp BI_RGB suportado\n", caminho);
        return -5;
    }

    topdown  = (h < 0);
    altura   = topdown ? -h : h;
    rowbytes = w * 3;
    pad      = (4 - (rowbytes % 4)) % 4;
    stride   = rowbytes + pad;

    if (fseek(f, (long)off, SEEK_SET) != 0) {
        fclose(f);
        return -6;
    }

    if (imagem_alocar(img, w, altura, 0, 0, 0) != 0) {
        fclose(f);
        return -7;
    }

    linha = (uint8_t *)malloc((size_t)stride);
    if (!linha) {
        imagem_liberar(img);
        fclose(f);
        return -8;
    }

    for (int r = 0; r < altura; r++) {
        int dst_row;
        uint8_t *dst;

        if (fread(linha, 1, (size_t)stride, f) != (size_t)stride) {
            free(linha);
            imagem_liberar(img);
            fclose(f);
            fprintf(stderr, "bmp_ler: dados truncados em '%s'\n", caminho);
            return -9;
        }

        dst_row = topdown ? r : (altura - 1 - r);
        dst = img->px + (size_t)dst_row * (size_t)w * 3u;

        for (int c = 0; c < w; c++) {
            /* BMP guarda BGR; convertemos para RGB */
            dst[c * 3 + 0] = linha[c * 3 + 2];
            dst[c * 3 + 1] = linha[c * 3 + 1];
            dst[c * 3 + 2] = linha[c * 3 + 0];
        }
    }

    free(linha);
    fclose(f);
    return 0;
}

int bmp_escrever(const char *caminho, const Imagem *img)
{
    FILE *f;
    uint8_t hdr[54];
    int rowbytes, pad, stride;
    uint8_t *linha;
    uint32_t tam_dados, tam_arq;

    if (!caminho || !img || !img->px)
        return -1;

    rowbytes = img->w * 3;
    pad      = (4 - (rowbytes % 4)) % 4;
    stride   = rowbytes + pad;
    tam_dados = (uint32_t)stride * (uint32_t)img->h;
    tam_arq   = 54u + tam_dados;

    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    wr32(hdr + 2,  tam_arq);
    wr32(hdr + 10, 54);            /* offset dos dados   */
    wr32(hdr + 14, 40);            /* BITMAPINFOHEADER   */
    wr32(hdr + 18, (uint32_t)img->w);
    wr32(hdr + 22, (uint32_t)img->h);
    wr16(hdr + 26, 1);             /* planos             */
    wr16(hdr + 28, 24);            /* bits por pixel     */
    wr32(hdr + 30, 0);             /* BI_RGB             */
    wr32(hdr + 34, tam_dados);
    wr32(hdr + 38, 3780);          /* ~96 dpi            */
    wr32(hdr + 42, 3780);

    f = fopen(caminho, "wb");
    if (!f) {
        fprintf(stderr, "bmp_escrever: nao foi possivel criar '%s'\n", caminho);
        return -2;
    }

    linha = (uint8_t *)calloc((size_t)stride, 1);
    if (!linha) {
        fclose(f);
        return -3;
    }

    if (fwrite(hdr, 1, sizeof(hdr), f) != sizeof(hdr)) {
        free(linha);
        fclose(f);
        return -4;
    }

    /* BMP e' guardado de baixo para cima */
    for (int r = img->h - 1; r >= 0; r--) {
        const uint8_t *src = img->px + (size_t)r * (size_t)img->w * 3u;
        for (int c = 0; c < img->w; c++) {
            linha[c * 3 + 0] = src[c * 3 + 2];
            linha[c * 3 + 1] = src[c * 3 + 1];
            linha[c * 3 + 2] = src[c * 3 + 0];
        }
        if (fwrite(linha, 1, (size_t)stride, f) != (size_t)stride) {
            free(linha);
            fclose(f);
            return -5;
        }
    }

    free(linha);
    if (fclose(f) != 0)
        return -6;

    return 0;
}
