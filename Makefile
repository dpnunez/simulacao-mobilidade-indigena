# Makefile para Simulação Híbrida MPI + OpenMP
# Território Indígena

CC = mpicc
# Linux
# CFLAGS = -fopenmp -O3 -Wall -Wextra -std=c99
# LDFLAGS = -fopenmp -lm

# macOs
LIBOMP_PREFIX = $(shell brew --prefix libomp)
CFLAGS = -Xpreprocessor -fopenmp -I$(LIBOMP_PREFIX)/include -O3 -Wall -Wextra -std=c99
LDFLAGS = -L$(LIBOMP_PREFIX)/lib -lomp -lm

TARGET = simulacao
SRC = simulacao.c

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $(TARGET) $(SRC) $(LDFLAGS)

clean:
	rm -f $(TARGET) *.o

# Execução padrão com 4 processos MPI
run: $(TARGET)
	mpirun -np 4 ./$(TARGET)

# Execução com número customizado de processos
run-np-%: $(TARGET)
	mpirun -np $* ./$(TARGET)

# Teste de escalabilidade
test-scaling: $(TARGET)
	@echo "=== Teste de Escalabilidade ==="
	@echo "1 processo:"
	@mpirun -np 1 ./$(TARGET)
	@echo "\n4 processos:"
	@mpirun -np 4 ./$(TARGET)
	@echo "\n9 processos:"
	@mpirun -np 9 ./$(TARGET)
	@echo "\n16 processos:"
	@mpirun -np 16 ./$(TARGET)

# Execução com diferentes números de threads OpenMP
test-threads: $(TARGET)
	@echo "=== Teste de Threads OpenMP ==="
	@echo "1 thread por processo:"
	@OMP_NUM_THREADS=1 mpirun -np 4 ./$(TARGET)
	@echo "\n2 threads por processo:"
	@OMP_NUM_THREADS=2 mpirun -np 4 ./$(TARGET)
	@echo "\n4 threads por processo:"
	@OMP_NUM_THREADS=4 mpirun -np 4 ./$(TARGET)
	@echo "\n8 threads por processo:"
	@OMP_NUM_THREADS=8 mpirun -np 4 ./$(TARGET)

help:
	@echo "Makefile para Simulação Híbrida MPI + OpenMP"
	@echo ""
	@echo "Alvos disponíveis:"
	@echo "  all            - Compila o programa (padrão)"
	@echo "  clean          - Remove arquivos compilados"
	@echo "  run            - Executa com 4 processos MPI"
	@echo "  run-np-N       - Executa com N processos MPI (ex: make run-np-8)"
	@echo "  test-scaling   - Testa com 1, 4, 9 e 16 processos"
	@echo "  test-threads   - Testa com diferentes números de threads OpenMP"
	@echo "  help           - Mostra esta mensagem"
	@echo ""
	@echo "Exemplos:"
	@echo "  make"
	@echo "  make run"
	@echo "  make run-np-8"
	@echo "  OMP_NUM_THREADS=4 mpirun -np 4 ./simulacao"
