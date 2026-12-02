#!/usr/bin/env bash
# =============================================================================
#  run_all.sh - compila, executa as duas politicas e valida o resultado.
#
#  Uso:
#     ./run_all.sh            (simulador + tempo real)
#     ./run_all.sh sim        (apenas simulador)
#     ./run_all.sh rt         (apenas tempo real)
#
#  Gera, alem das imagens em mosaico (output_<alg>.bmp):
#     output_<alg>_overlay.bmp  last-writer-wins, todos os jobs
#     output_<alg>_blend.bmp    media de todas as escritas
#
#  Para o modo tempo real sem senha, execute UMA vez:
#     make setup-rt
# =============================================================================
set -u
cd "$(dirname "$0")"

MODO="${1:-tudo}"
OPCOES="--overlay --blend"

echo "### compilando"
make -s || exit 1

if [ "$MODO" = "tudo" ] || [ "$MODO" = "sim" ]; then
    echo
    echo "### SIMULADOR DETERMINISTICO (RM e DM)"
    ./escalonador sim $OPCOES
fi

if [ "$MODO" = "tudo" ] || [ "$MODO" = "rt" ]; then
    echo
    echo "### EXECUCAO EM TEMPO REAL (pthreads + SCHED_FIFO)"

    if ! getcap ./escalonador 2>/dev/null | grep -q cap_sys_nice; then
        echo "AVISO: o binario nao tem CAP_SYS_NICE."
        echo "       Rode uma vez:  make setup-rt"
    fi

    RT=$(cat /proc/sys/kernel/sched_rt_runtime_us 2>/dev/null || echo "?")
    if [ "$RT" != "-1" ]; then
        echo "AVISO: sched_rt_runtime_us=$RT (throttling de 95%)."
        echo "       Com U~0.98 isso estrangula as threads. Rode: make setup-rt"
    fi

    ./escalonador rt $OPCOES
fi

echo
echo "### Comparacao simulador x tempo real"
for a in rm dm; do
    for sufixo in "" "_overlay" "_blend"; do
        s="output_${a}${sufixo}.bmp"
        r="output_${a}${sufixo}_rt.bmp"
        if [ -f "$s" ] && [ -f "$r" ]; then
            if cmp -s "$s" "$r"; then
                echo "  $s == $r  (identicas)"
            else
                echo "  $s != $r  (diferem)"
            fi
        fi
    done
done

echo
echo "### Arquivos gerados"
ls -1 output_*.bmp log_*.txt timeline_*.txt timeline_*.svg 2>/dev/null
