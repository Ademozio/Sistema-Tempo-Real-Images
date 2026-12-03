#include "tarefa_comum.h"

static const char *NOME_ARQUIVO = "imagens/image1.bmp";
#define PIXELS_POR_UNIDADE (PIXELS / 29)
#define UNIDADES_TAREFA1 2

int main(int argc, char **argv) {
    int tarefa_atual = 0;

    if (LerTarefa(&tarefa_atual) != 0) {
        tarefa_atual = 0;
    }

    if (tarefa_atual != 1) {
        printf("TAREFA 1: aguardando (TAREFA=%d, esperado 1)\n", tarefa_atual);
        return 0;
    }

    Imagem src;
    if (bmp_ler(NOME_ARQUIVO, &src) != 0) {
        return 1;
    }

    /* Cada tarefa processa do pixel 0 ate' sua unidade computation within its own image */
    long long p0 = 0;
    long long p1 = UNIDADES_TAREFA1 * PIXELS_POR_UNIDADE;  /* 2 units = pixels 0-54235 */

    if (p1 > PIXELS) p1 = PIXELS;

    Imagem dst;
    imagem_alocar(&dst, LARGURA, ALTURA, 0, 0, 0);

    const Celula *c = &CELULAS[0];

    /* Preencher a celula inteira proporcionalmente, deixando lacunas pretas removidas */
    long long task_pixel_count = p1 - p0;

    for (long long p = p0; p < p1; p++) {
        /* Proporcional mapping: mapear pixel p da tarefa para linha/coluna completa da celula */
        int sr = (int)((p - p0) * (ALTURA - 1) / (task_pixel_count - 1));
        int sc = (int)((p - p0) * (LARGURA - 1) / (task_pixel_count - 1));

        int dr = c->y0 + (sr * c->h) / (ALTURA - 1);
        int dc = c->x0 + (sc * c->w) / (LARGURA - 1);

        size_t si = (size_t)p * 3u;
        size_t di = ((size_t)dr * (size_t)LARGURA + (size_t)dc) * 3u;

        dst.px[di + 0] = src.px[si + 0];
        dst.px[di + 1] = src.px[si + 1];
        dst.px[di + 2] = src.px[si + 2];
    }

    /* Distribuir os 10 pixels remanentes (PIXELS - 29*27118 = 10) */
    /* Os pixels nao processados ficam em preto (zero-initialized), ja que
       29 * 27118 = 786422, sobrando 10 pixels para preencher at� 786432.
       Para distribuir de forma justa, podemos processar pixels extras nas ultimas tarefas. */

    if (bmp_escrever(FILE_SAIDA, &dst) != 0) {
        fprintf(stderr, "TAREFA 1: erro ao gravar %s\n", FILE_SAIDA);
    } else {
        printf("TAREFA 1: gravou pixels de 0 a %lld em %s (%lld pixels)\n", p1 - 1, FILE_SAIDA, p1);
    }

    imagem_liberar(&dst);

    /* Verificar deadline: se timeout, abortar tarefa */
    /* TODO: implementar verificacao de deadline baseada em tempo real */

    GravarTarefa(2);

    printf("TAREFA 1: terminou. Próxima tarefa: TAREFA=2\n");
    return 0;
}