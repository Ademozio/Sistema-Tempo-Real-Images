#!/usr/bin/env bash
set -u

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$DIR"

REPETICOES="${1:-1}"

echo "0" > PATUAL.TXT
echo "1" > TAREFA

echo "=== Iniciando processamento de 5 tarefas em tempo real ==="

for ((rep = 1; rep <= REPETICOES; rep++)); do
    echo "=== Ciclo $rep ==="

    iter=0
    MAX_ITER=50

    while [ "$iter" -lt "$MAX_ITER" ]; do
        iter=$((iter + 1))

        TAREFA_ATUAL=$(cat TAREFA 2>/dev/null || echo "0")

        if [ "$TAREFA_ATUAL" = "0" ]; then
            echo "1" > TAREFA
            continue
        fi

        echo "Executando TAREFA $TAREFA_ATUAL..."

        case "$TAREFA_ATUAL" in
            1)
                "$DIR/tarefa1"
                ;;
            2)
                "$DIR/tarefa2"
                ;;
            3)
                "$DIR/tarefa3"
                ;;
            4)
                "$DIR/tarefa4"
                ;;
            5)
                "$DIR/tarefa5"
                ;;
            *)
                echo "1" > TAREFA
                break
                ;;
        esac

        sleep 0.1

        TAREFA_NOVA=$(cat TAREFA 2>/dev/null || echo "0")
        if [ "$TAREFA_NOVA" -lt 1 ] || [ "$TAREFA_NOVA" -gt 5 ]; then
            echo "1" > TAREFA
            break
        fi

        # Verificar se a tarefa atual completou exitosamente
        # Se TAREFA_NOVA voltou ao valor esperado, continua; caso contrário, reinicia ciclo
        if [ "$TAREFA_NOVA" = "1" ]; then
            echo "Ciclo completo! Todas as 5 tarefas executaram."
            break 2
        fi

    done

    if [ "$iter" -ge "$MAX_ITER" ]; then
        echo "Aviso: maximo de iterações atingido no ciclo $rep"
    fi

    if [ "$rep" -lt "$REPETICOES" ]; then
        sleep 0.5
    fi
done

echo "=== Processamento concluido ==="
echo ""
echo "Verificando imagem combinada..."
if [ -f "output_completo.bmp" ]; then
    echo "Imagem combinada output_completo.bmp encontrada:"
    ls -la output_completo.bmp
else
    echo "Aviso: output_completo.bmp nao encontrado"
fi

ls -la output_tarefa*.bmp 2>/dev/null || echo "Nenhum output_tarefa*.bmp encontrado"