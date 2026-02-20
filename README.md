# Simulação Distribuída de Território Indígena
## Modelo Híbrido MPI + OpenMP

Implementação de simulação paralela e distribuída de grupos familiares indígenas se deslocando em território modelado como grid 2D, utilizando MPI para distribuição espacial e OpenMP para paralelismo intra-processo.

---

## 📋 Descrição do Problema

Este projeto simula o deslocamento sazonal de grupos familiares indígenas em um território organizado de forma distribuída e não centralizada. O território é modelado como um grid 2D onde:

- **Agentes** representam grupos familiares que tomam decisões locais
- **Células** do grid possuem diferentes tipos (aldeia, pesca, coleta, roçado, área interditada) e recursos
- **Sazonalidade** afeta acessibilidade e regeneração de recursos
- **Paralelismo híbrido** permite simulação de grande escala

---

## 🏗️ Arquitetura da Solução

### Distribuição Espacial (MPI)
- O grid global é particionado em blocos retangulares contíguos
- Cada processo MPI gerencia um subgrid local
- Agentes podem migrar entre processos quando saem de uma região
- Troca de halo implementada para comunicação de bordas

### Paralelismo Intra-Processo (OpenMP)
- Processamento massivo de agentes paralelizado
- Atualização de células do grid paralelizada com `collapse(2)`
- Carga sintética proporcional ao recurso da célula

---

## 📦 Estruturas de Dados Principais

### Célula
```c
typedef struct {
    TipoCelula tipo;        // ALDEIA, PESCA, COLETA, ROCADO, INTERDITADA
    double recurso;          // Capacidade de sustentar agentes
    int acessivel;          // Depende da estação
    double consumo_acumulado; // Consumo no ciclo atual
} Celula;
```

### Agente
```c
typedef struct {
    int x, y;      // Posição global no grid
    double energia; // Estado interno do agente
} Agente;
```

### Grid Local
```c
typedef struct {
    int local_w, local_h;   // Dimensões do subgrid
    int offset_x, offset_y; // Offset no grid global
    Celula **celulas;       // Matriz local
    Celula **halo;          // Bordas dos vizinhos
} GridLocal;
```

---

## 🔄 Fluxo do Algoritmo

### Loop Principal (cada ciclo)
1. **Atualização de Estação** - Alterna SECA/CHEIA a cada S ciclos
2. **Troca de Halo (MPI)** - Sincroniza bordas entre processos vizinhos
3. **Processar Agentes (OpenMP)**
   - Executar carga sintética proporcional ao recurso
   - Decidir movimento baseado em células vizinhas
   - Consumir recursos
4. **Migrar Agentes (MPI)** - `MPI_Alltoallv` para redistribuir agentes
5. **Atualizar Grid (OpenMP)** - Regenerar recursos, aplicar consumo
6. **Métricas Globais (MPI)** - Agregar estatísticas com `MPI_Reduce`

---

## 🛠️ Compilação e Execução

### Requisitos
- MPI (OpenMPI ou MPICH)
- Compilador C com suporte a OpenMP (gcc, clang)
- make

### Compilar
```bash
cd projeto_implementacao
make
```

### Executar

**Execução padrão (4 processos MPI):**
```bash
make run
```

**Execução customizada:**
```bash
# 8 processos MPI, 4 threads OpenMP por processo
OMP_NUM_THREADS=4 mpirun -np 8 ./simulacao
```

**Usando o Makefile:**
```bash
make run-np-16          # 16 processos MPI
make test-scaling       # Teste com 1, 4, 9, 16 processos
make test-threads       # Teste com 1, 2, 4, 8 threads
```

### Script de Teste Automatizado
```bash
./run_tests.sh
```

---

## ⚙️ Parâmetros da Simulação

Os parâmetros podem ser ajustados no código fonte (`main`):

```c
params.W = 512;         // Largura do grid global
params.H = 512;         // Altura do grid global
params.T = 100;         // Número total de ciclos
params.S = 10;          // Ciclos por estação
params.N_agents = 1000; // Número de agentes
params.num_threads = 4; // Threads OpenMP por processo
```

---

## 🔑 Aspectos Importantes da Implementação

### 1. Particionamento Determinístico
- Grid inicializado com `SEED_BASE` fixo para reprodutibilidade
- Tipos de células determinados por função hash baseada em coordenadas globais

### 2. Carga Sintética
```c
void executar_carga_sintetica(double recurso) {
    int custo = (int)(recurso * 10);
    if (custo > MAX_CARGA_SINTETICA) custo = MAX_CARGA_SINTETICA;

    volatile double x = 0.0;
    for (int c = custo; c >= 0; c--) {
        x += sqrt(c * 1.5) * 0.001;
    }
}
```
- Representa custo de decisão do agente
- Proporcional ao recurso local
- Limitado por `MAX_CARGA_SINTETICA`

### 3. Migração de Agentes (MPI)
```c
// Classificar agentes por processo destino
// Usar MPI_Alltoall para trocar contagens
// Usar MPI_Alltoallv para trocar dados
MPI_Alltoallv(send_buffer, tamanhos_envio, send_displs, MPI_BYTE,
              agentes_recebidos, recv_counts, recv_displs, MPI_BYTE,
              MPI_COMM_WORLD);
```

### 4. Paralelismo OpenMP
```c
// Processamento de agentes
#pragma omp parallel
{
    #pragma omp for
    for (int i = 0; i < count; i++) {
        // Carga sintética, decisão, consumo
    }
}

// Atualização do grid
#pragma omp parallel for collapse(2)
for (int i = 0; i < grid->local_h; i++) {
    for (int j = 0; j < grid->local_w; j++) {
        // Regeneração e consumo
    }
}
```

### 5. Troca de Halo
- Implementada com `MPI_Sendrecv` para vizinhos diretos (N, S, E, W)
- Permite que agentes avaliem células nas bordas de outros processos

---

## 📊 Saída do Programa

```
=== Simulação de Território Indígena ===
Grid global: 512x512
Ciclos: 100 (sazonalidade a cada 10 ciclos)
Agentes: 1000
Processos MPI: 4
Threads OpenMP por processo: 4
=======================================

Iniciando simulação...
Ciclo 0: Agentes=1000, Energia média=122.45, Recurso total=13107200.00
Ciclo 10: Mudança de estação -> CHEIA
Ciclo 10: Agentes=1000, Energia média=135.67, Recurso total=13245680.00
...
Ciclo 90: Agentes=1000, Energia média=128.32, Recurso total=13198450.00

Simulação concluída.
```

---

## 🎯 Objetivos Alcançados

✅ **Distribuição espacial com MPI**
- Particionamento do grid em subgrids
- Troca de halo entre processos vizinhos
- Migração de agentes com `MPI_Alltoallv`

✅ **Paralelismo intra-processo com OpenMP**
- Processamento massivo de agentes
- Atualização paralela do grid com `collapse(2)`
- Carga sintética justificando paralelismo

✅ **Modelo multiagente**
- Agentes com decisão local baseada em recursos
- Consumo e regeneração de recursos
- Sazonalidade afetando dinâmica

✅ **Escalabilidade**
- Código preparado para múltiplos processos MPI
- Threads OpenMP configuráveis
- Carga balanceada por particionamento espacial

---

## 📝 Notas de Implementação

### Simplificações Adotadas
- Halo implementado apenas para vizinhos diretos (4-conectividade)
- Agentes avaliam apenas vizinhança 8-conectada
- Dimensões do grid assumidas múltiplas do número de processos
- Sem tratamento de condições de contorno periódicas

### Extensões Possíveis
- Balanceamento dinâmico de carga
- Halo para vizinhos diagonais (8-conectividade completa)
- Persistência de estado (checkpointing)
- Visualização gráfica da simulação
- Parâmetros configuráveis por arquivo
- Profiling de desempenho detalhado

---

## 📚 Referências

- Especificação do projeto: Simulação de território indígena com grupos familiares
- MPI Standard: <https://www.mpi-forum.org/>
- OpenMP API: <https://www.openmp.org/>

---

## 👤 Autor

Implementação para disciplina de Introdução à Programação Paralela e Distribuída (IPPD)

---

## 📄 Licença

Código educacional para fins acadêmicos.
