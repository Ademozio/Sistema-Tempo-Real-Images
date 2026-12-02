# Trabalho de Sistemas de Tempo Real — Escalonamento RM × DM

**Disciplina:** Sistemas de Tempo Real — Prof. Laerte de Marque
**Tema:** escalonamento por prioridade fixa, preemptivo, com processamento de imagens

---

## 1. Objetivo

Cinco tarefas de tempo real, cada uma responsável por processar uma imagem
1024×768 (786 432 pixels), são escalonadas por dois algoritmos de prioridade
fixa:

* **RM — Rate Monotonic:** prioridade pelo **menor período**;
* **DM — Deadline Monotonic:** prioridade pelo **menor deadline**.

Cada algoritmo gera **uma única imagem combinada** (`output_rm.bmp` e
`output_dm.bmp`) com o resultado das cinco tarefas.

> Observação sobre a correção do professor (“é para fazer só o D”): o
> enunciado também pede as duas imagens. Este trabalho entrega **as duas**
> políticas, com **DM como a principal** (é a única estritamente escalonável
> para este conjunto) e RM como comparação.

---

## 2. Conjunto de tarefas e unidade de tempo

| Tarefa | Período (T) | Computação (C) | Deadline (D) | Imagem |
|--------|------------:|---------------:|-------------:|--------|
| TASK1  | 50  | 2 | 90  | `imagens/image1.bmp` |
| TASK2  | 40  | 3 | 95  | `imagens/image2.bmp` |
| TASK3  | 30  | 7 | 100 | `imagens/image3.bmp` |
| TASK4  | 45  | 8 | 115 | `imagens/image4.bmp` |
| TASK5  | 20  | 9 | 125 | `imagens/image5.bmp` |

**Unidade de tempo escolhida: 1 unidade = 10 ms.**

Assim, `C` é o **tempo de CPU** que a tarefa consome por job, e o
hiperperíodo vale

```
H = lcm(50, 40, 30, 45, 20) = 1800 unidades = 18 s
```

Utilização total:

```
U = 2/50 + 3/40 + 7/30 + 8/45 + 9/20 = 0,9761  (97,61 %)
```

O limite de escalonabilidade do RM para n = 5 é
`5·(2^(1/5) − 1) = 0,7435`. Como `U = 0,976 > 0,7435`, **RM não é garantido
pelo teste suficiente** — a verificação exata (RTA) confirma que ele falha.
DM, por ter prazos maiores, é escalonável.

---

## 3. Mapeamento pixel → tempo

Cada job de uma tarefa processa a imagem inteira (786 432 pixels) ao longo de
`C` unidades. A taxa é, portanto:

```
pixels por unidade = 786432 / C
```

| Tarefa | C | pixels/unidade | divisão exata |
|--------|---|---------------|----------------|
| TASK1 | 2 | 393 216 | exata |
| TASK2 | 3 | 262 144 | exata |
| TASK3 | 7 | ≈112 347,43 | 3 unidades de 112 348 + 4 de 112 347 |
| TASK4 | 8 | 98 304 | exata |
| TASK5 | 9 | ≈ 87 381,33 | 3 unidades de 87 382 + 6 de 87 381 |

Quando a divisão não é exata, o resto é distribuído entre as unidades
(implementado por `p_u = floor((u+1)·P/C) − floor(u·P/C)`), de modo que a
soma fecha exatamente em `P = 786 432` pixels. A cada unidade a tarefa lê
esses pixels da sua imagem (é calculado um *checksum* que comprova a leitura).

---

## 4. Imagem combinada

A saída é sempre **1024×768**, dividida em 5 células disjuntas — assim as
tarefas nunca escrevem no mesmo pixel e não é preciso sincronizar a imagem:

```
+-----------+-----------+-----------+
|   TASK1   |   TASK2   |   TASK3   |   341/342 x 384
|  341x384  |  341x384  |  342x384  |
+-----------+-----------+-----------+
|      TASK4 (512x384)  |  TASK5 (512x384)  |
+-----------------------+-------------------+
```

O pixel `p` (ordem raster da imagem de origem) é escrito na célula em
`linha = y0 + (p/1024)·altura_celula/768` e `coluna = x0 + (p%1024)·largura_celula/1024`.
Consequência: o preenchimento da célula **avança de cima para baixo** conforme
a tarefa executa, então uma tarefa que perde o deadline deixa visível a parte
não processada (fundo escuro), com o rótulo em vermelho (`T1!`).

### 4.1 Modo overlay (`--overlay`)

Além do mosaico, o programa gera uma **segunda visualização** sem células: as
cinco tarefas escrevem no **mesmo canvas 1024×768**, nas mesmas coordenadas da
imagem de origem. A regra é *last-writer-wins*: quando a tarefa processa os
pixels `[p0,p1)` de uma unidade, faz `dst[p] = src_tarefa[p]`; não há blending
nem sincronização. São usados **todos os jobs do hiperperíodo**, na ordem real
de execução, então jobs posteriores sobrescrevem os anteriores. Um job
abortado no deadline simplesmente para de escrever; os pixels que ele não
alcançou ficam como estavam. O canvas começa preto e, por padrão, não tem
bordas nem rótulos (`--labels` desenha `RM`/`DM` no canto).

```bash
./escalonador sim --overlay          # output_rm_overlay.bmp, output_dm_overlay.bmp
./escalonador sim --overlay --blend  # + output_rm_blend.bmp, output_dm_blend.bmp
./escalonador rt  --overlay --blend  # + as versões *_rt.bmp
```

**Resultado importante:** como cada job processa a imagem *inteira* (C
unidades × P/C pixels), o último job a executar reescreve todo o canvas. Com
este conjunto de tarefas, o overlay final é dominado por uma única tarefa:

| algoritmo | tarefa que ficou com todos os pixels | imagem |
|---|---|---|
| RM | TASK1 | Einstein |
| DM | TASK5 | Da Vinci |

A tabela `pixels_finais` do log comprova (`TASK1 = 786432` no RM,
`TASK5 = 786432` no DM). Os dois overlays são **visualmente diferentes**
(Retrato A × Retrato E), mas não são uma mistura — a mistura aparece no
*blend*.

### 4.2 Blend (`--blend`)

O blend mantém, por pixel, a soma das cores e o número de escritas, e grava a
média. É a visualização que de fato mistura as cinco imagens (efeito
"fantasma"), e muda entre RM e DM porque o número de jobs/escritas de cada
tarefa muda (no RM a TASK1 perde 3 jobs). Contagens no hiperperíodo:

| Tarefa | escritas RM | escritas DM | dono final RM | dono final DM |
|---|---:|---:|---:|---:|
| TASK1 | 27 131 904 | 28 311 552 | 786 432 | 0 |
| TASK2 | 35 389 440 | 35 389 440 | 0 | 0 |
| TASK3 | 47 185 920 | 47 185 920 | 0 | 0 |
| TASK4 | 31 457 280 | 31 457 280 | 0 | 0 |
| TASK5 | 70 778 880 | 70 778 880 | 0 | 786 432 |

(1 job completo escreve 786 432 pixels; um job abortado escreve só o prefixo
que alcançou.) As versões em tempo real (`*_overlay_rt.bmp`, `*_blend_rt.bmp`)
saíram **byte a byte idênticas** às do simulador.

---

## 5. Decisões de projeto

1. **Liberações periódicas em um hiperperíodo (1800 unidades), todas em t = 0.**
   Como `D > T` para todas as tarefas, os jobs se sobrepõem (TASK5 chega a ter
   até 7 jobs pendentes ao mesmo tempo). Simular apenas uma liberação em `t = 0`
   não exercitaria esse comportamento nem a utilização de 98 %. A liberação
   síncrona em `t = 0` é justamente o **instante crítico**, o pior caso para
   prioridade fixa. O simulador roda até `H + Dmax = 1925` unidades para
   verificar também o deadline do último job liberado.

2. **Deadline perdido é tratado por job.** No instante do deadline, o job que
   não terminou é **abortado imediatamente** (o trabalho restante é descartado)
   e o escalonador continua com os demais jobs. Jobs futuros da mesma tarefa
   continuam sendo liberados — a tarefa não é removida do sistema. Essa é a
   leitura de “parar a tarefa e continuar com a próxima”: o job infrator é
   parado, o sistema segue.

3. **Jobs da mesma tarefa são atendidos em FIFO** (o mais antigo primeiro)
   quando se sobrepõem, como em um escalonador de prioridade fixa real.

4. **A imagem é gerada pelo job #0 de cada tarefa.** O primeiro job é o
   instante crítico e mostra o pior caso. Os jobs periódicos seguintes são
   simulados e registrados no log (para o relatório de escalonabilidade), mas
   não alteram a imagem — caso contrário um job posterior bem-sucedido
   “esconderia” a falha do primeiro.

---

## 6. Prioridades

**RM** (menor período ⇒ maior prioridade):

| Prioridade | 0 (maior) | 1 | 2 | 3 | 4 (menor) |
|---|---|---|---|---|---|
| Tarefa | TASK5 (T=20) | TASK3 (30) | TASK2 (40) | TASK4 (45) | TASK1 (50) |

**DM** (menor deadline ⇒ maior prioridade):

| Prioridade | 0 (maior) | 1 | 2 | 3 | 4 (menor) |
|---|---|---|---|---|---|
| Tarefa | TASK1 (D=90) | TASK2 (95) | TASK3 (100) | TASK4 (115) | TASK5 (125) |

Note que a ordem do DM é exatamente `TASK1 → TASK2 → TASK3 → TASK4 → TASK5`,
o que corresponde ao fluxo descrito no enunciado (“rodar a Tarefa 1, depois a
2, …”), sempre de forma preemptiva.

---

## 7. Análise de tempo de resposta (RTA de Tindell, para D > T)

Como `D > T`, um job pode conviver com o job seguinte da mesma tarefa
(auto-interferência). A análise considera o *busy period* e todos os jobs:

```
w_i(q) = (q+1)·C_i + Σ_{j∈hp(i)} ceil(w_i(q)/T_j)·C_j
R_i(q) = w_i(q) − q·T_i
```

| Tarefa | RM: R_max | RM: D | RM | DM: R_max | DM: D | DM |
|---|---:|---:|:--:|---:|---:|:--:|
| TASK5 | 9 | 125 | OK | 38 | 125 | OK |
| TASK3 | 16 | 100 | OK | 12 | 100 | OK |
| TASK2 | 19 | 95 | OK | 5 | 95 | OK |
| TASK4 | 55 | 115 | OK | 20 | 115 | OK |
| TASK1 | **117** | **90** | **FALHA** | 2 | 90 | OK |

**RM:** `R(TASK1) = 117 > D = 90` ⇒ conjunto **não escalonável**.
**DM:** todos os `R_max ≤ D` ⇒ conjunto **escalonável**.

---

## 8. Resultados da simulação (hiperperíodo completo)

### RM

| Tarefa | jobs | ok | perdidos | resp_min | resp_max |
|---|---:|---:|---:|---:|---:|
| TASK1 | 36 | 33 | **3** | 6 | 90 |
| TASK2 | 45 | 45 | 0 | 12 | 19 |
| TASK3 | 60 | 60 | 0 | 7 | 16 |
| TASK4 | 40 | 40 | 0 | 15 | 55 |
| TASK5 | 90 | 90 | 0 | 9 | 9 |

Preempções: 92 · ocupação no hiperperíodo: 97,44 %

**Deadlines perdidos (todos em TASK1):**

| instante | job | deadline | executado |
|---|---:|---:|---:|
| t = 90 | #0 | 90 | 1/2 (393 216 px) |
| t = 1190 | #22 | 1190 | 1/2 (393 216 px) |
| t = 1540 | #29 | 1540 | 1/2 (393 216 px) |

Por que o job #0 falha: até `t = 79` todas as tarefas de prioridade maior já
liberadas somam exatamente 79 unidades de execução; TASK1 executa 1 unidade
em `[79, 80)`. Em `t = 80` são liberados TASK5 (9 unidades) e TASK2 (3), que
ocupam a CPU até `t = 90`, quando TASK1 perde o deadline com apenas metade da
imagem processada. Na imagem `output_rm.bmp`, a célula `T1!` mostra
exatamente a metade superior processada.

### DM

| Tarefa | jobs | ok | perdidos | resp_min | resp_max |
|---|---:|---:|---:|---:|---:|
| TASK1 | 36 | 36 | 0 | 2 | 2 |
| TASK2 | 45 | 45 | 0 | 3 | 5 |
| TASK3 | 60 | 60 | 0 | 7 | 12 |
| TASK4 | 40 | 40 | 0 | 8 | 20 |
| TASK5 | 90 | 90 | 0 | 10 | 38 |

Preempções: 100 · ocupação no hiperperíodo: 97,61 %

**Nenhum deadline perdido.** Todas as 5 células de `output_dm.bmp` ficam
completas.

---

## 9. Compilação e execução

```bash
cd ~/sistemas_tempo_real
make                     # gcc -O2 -Wall -Wextra -std=gnu11 -pthread ... -lm

./escalonador sim        # simulador determinístico (RM + DM)
./escalonador sim dm     # somente DM
./escalonador sim --overlay --blend   # mosaico + overlay + blend
./escalonador rt         # execução em tempo real (pthreads/SCHED_FIFO)
./escalonador rt --overlay --blend    # idem, em tempo real
```

Ou tudo de uma vez:

```bash
./run_all.sh
```

Comando `gcc` equivalente, sem Makefile:

```bash
gcc -O2 -Wall -Wextra -std=gnu11 -pthread -o escalonador escalonador.c bmp.c -lm
```

### Preparação do modo tempo real (uma única vez)

A VM tem kernel **PREEMPT_RT** (`/sys/kernel/realtime = 1`), mas o limite de
prioridade para usuário comum é 0 (`ulimit -r = 0`) e o *throttling* de banda
RT vem em 95 % — insuficiente para `U ≈ 98 %`. Faça:

```bash
make setup-rt
# equivale a:
#   sudo setcap cap_sys_nice+ep ./escalonador
#   sudo sysctl -w kernel.sched_rt_runtime_us=-1
```

Sem isso o programa avisa e cai para `SCHED_OTHER` (a escala deixa de ser
fiel). Alternativa: `sudo ./escalonador rt`.

---

## 10. Modo tempo real (validação no Linux)

O simulador é determinístico e é quem gera as imagens oficiais. Para atender
ao requisito de “executar em Linux com recursos de tempo real”, o programa
possui um segundo motor (`rt`) que reproduz a mesma escala em hardware:

* **1 thread por tarefa** (`pthreads`), afinidade fixa no **CPU 0** (modelo
  uniprocessador);
* **`SCHED_FIFO`** com prioridade derivada de RM/DM (80…76);
* liberações periódicas com **`clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME)`**;
* cada unidade consome exatamente **10 ms de tempo de CPU**, medido com
  **`CLOCK_THREAD_CPUTIME_ID`** (assim a computação é `C × 10 ms`, e não tempo
  de parede);
* uma thread **watchdog** detecta o deadline perdido no instante exato e
  aborta o job;
* `mlockall` para evitar *page faults*.

Resultado (janela de 130 unidades, suficiente para todos os primeiros jobs):

| Tarefa | RM job#0 | RM pixels | DM job#0 | DM pixels |
|---|---|---:|---|---:|
| TASK1 | **PERDIDO** | 393 216 | OK | 786 432 |
| TASK2 | OK | 786 432 | OK | 786 432 |
| TASK3 | OK | 786 432 | OK | 786 432 |
| TASK4 | OK | 786 432 | OK | 786 432 |
| TASK5 | OK | 786 432 | OK | 786 432 |

As imagens do modo RT (`output_rm_rt.bmp`, `output_dm_rt.bmp`) saem
**byte a byte idênticas** às do simulador — o `run_all.sh` verifica isso com
`cmp`. Isso mostra que o modelo abstrato e a execução real concordam.

Detalhe de granularidade: no modo RT uma unidade de 10 ms é atômica. Se o
deadline vence no meio de uma unidade já iniciada, essa unidade termina e só
depois o job é abortado (por isso o log pode mostrar `exec=0/2` na linha
`MISS` e `pixels=393216` na linha `ABORT` seguinte). O simulador, por usar
tempo inteiro, aborta exatamente no deadline. O resultado final (pixels
processados e imagem) é o mesmo nos dois casos.

---

## 11. Arquivos gerados

| Arquivo | Conteúdo |
|---|---|
| `escalonador.c`, `bmp.c`, `bmp.h` | código-fonte em C |
| `Makefile` | compilação (`make`, `make setup-rt`) |
| `run_all.sh` | executa tudo e compara |
| `output_rm.bmp` | imagem combinada — Rate Monotonic |
| `output_dm.bmp` | imagem combinada — Deadline Monotonic |
| `output_rm_rt.bmp`, `output_dm_rt.bmp` | idem, geradas pelo modo tempo real |
| `output_rm_overlay.bmp`, `output_dm_overlay.bmp` | overlay last-writer-wins, todos os jobs |
| `output_rm_blend.bmp`, `output_dm_blend.bmp` | média de todas as escritas (blend) |
| `output_*_overlay_rt.bmp`, `output_*_blend_rt.bmp` | idem, geradas em tempo real |
| `log_rm.txt`, `log_dm.txt` | log completo: liberações, execuções, preempções, deadlines perdidos, RTA e resumo |
| `log_rm_rt.txt`, `log_dm_rt.txt` | log da execução em tempo real (política/prioridade efetivas, atrasos) |
| `timeline_rm.txt`, `timeline_dm.txt` | linha do tempo em texto (primeiras 200 unidades) |
| `timeline_rm.svg`, `timeline_dm.svg` | linha do tempo gráfica do hiperperíodo inteiro |

O log traz, para cada intervalo de execução, a forma
`[t= a..b] RUN TASKn job#k (prio p)`, além de `RELEASE`, `DONE`, `MISS` e
`ABORTADO`, permitindo reconstruir toda a escala.

---

## 12. Conclusão

* Com `U = 97,6 %` e `D > T`, o conjunto é pesado: RM **falha** (TASK1 tem
  `R = 117 > D = 90` e perde 3 deadlines no hiperperíodo), enquanto **DM é
  escalonável** e não perde nenhum deadline.
* A troca de critério de prioridade (período → deadline) é o que torna o
  conjunto viável: no DM a tarefa mais crítica em prazo (TASK1, `D = 90`) é
  executada primeiro, o que reduz o seu tempo de resposta de 117 para 2
  unidades.
* As imagens evidenciam o resultado: em RM a célula `T1!` fica pela metade;
  em DM as cinco células ficam completas.
* O mesmo escalonamento foi reproduzido em tempo real com `SCHED_FIFO` sobre
  kernel PREEMPT_RT, gerando imagens idênticas às da simulação.
* No modo `--overlay` (todos os jobs, last-writer-wins), o overlay final é
  dominado pelo último job — TASK1 no RM e TASK5 no DM — porque cada job
  reescreve a imagem inteira. O `--blend` é a visualização que de fato mistura
  as cinco imagens; as versões em tempo real saíram idênticas às do simulador.
