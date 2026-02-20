#!/bin/bash
# Script de teste para Simulação Híbrida MPI + OpenMP

echo "========================================"
echo "Teste da Simulação de Território Indígena"
echo "========================================"
echo ""

# Compilar o programa
echo "[1/4] Compilando..."
make clean > /dev/null 2>&1
make
if [ $? -ne 0 ]; then
    echo "Erro na compilação!"
    exit 1
fi
echo "✓ Compilação bem-sucedida"
echo ""

# Teste básico com 4 processos
echo "[2/4] Teste básico (4 processos MPI, 2 threads OpenMP)..."
OMP_NUM_THREADS=2 mpirun -np 4 ./simulacao
if [ $? -ne 0 ]; then
    echo "Erro na execução!"
    exit 1
fi
echo "✓ Teste básico concluído"
echo ""

# Teste de escalabilidade MPI
echo "[3/4] Teste de escalabilidade MPI..."
for np in 1 4 9; do
    echo "  - Executando com $np processo(s)..."
    OMP_NUM_THREADS=2 mpirun -np $np ./simulacao > /dev/null 2>&1
    if [ $? -ne 0 ]; then
        echo "  ✗ Falha com $np processo(s)"
    else
        echo "  ✓ Sucesso com $np processo(s)"
    fi
done
echo ""

# Teste de threads OpenMP
echo "[4/4] Teste de threads OpenMP (4 processos MPI)..."
for threads in 1 2 4; do
    echo "  - Executando com $threads thread(s) por processo..."
    OMP_NUM_THREADS=$threads mpirun -np 4 ./simulacao > /dev/null 2>&1
    if [ $? -ne 0 ]; then
        echo "  ✗ Falha com $threads thread(s)"
    else
        echo "  ✓ Sucesso com $threads thread(s)"
    fi
done
echo ""

echo "========================================"
echo "Todos os testes concluídos!"
echo "========================================"
