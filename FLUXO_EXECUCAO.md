# Fluxo de Execução — Simulação Híbrida MPI + OpenMP

## Visão Geral

Este documento explica, passo a passo, como o programa `simulacao.c` é executado, desde o lançamento até o término. O objetivo é ser **didático**: cada fase é explicada com o *porquê* das decisões de paralelismo.

---

## 1. Lançamento do Programa

Quando executamos:

```bash
mpirun -np 4 ./simulacao
```

O `mpirun` lança **4 cópias idênticas** do programa `simulacao`. Cada cópia é um **processo MPI** independente, com sua própria memória. Eles podem estar no mesmo computador (em núcleos diferentes) ou em máquinas distintas de um cluster.

```
mpirun -np 4 ./simulacao
        │
        ├── Processo 0 (rank=0)  ← "líder", imprime saídas
        ├── Processo 1 (rank=1)
        ├── Processo 2 (rank=2)
        └── Processo 3 (rank=3)
```

> **Ponto-chave**: todos os 4 processos executam o MESMO código. A diferença é que cada um tem um `rank` diferente (0, 1, 2, 3), e usamos esse rank para decidir qual parte do trabalho cada um faz.

---

## 2. Inicialização (executada por TODOS os processos)

### 2.1. MPI_Init — Ativando a comunicação

```c
MPI_Init(&argc, &argv);
MPI_Comm_rank(MPI_COMM_WORLD, &rank);    // "Quem sou eu?"
MPI_Comm_size(MPI_COMM_WORLD, &nprocs);  // "Quantos somos?"
```

Cada processo descobre seu identificador (`rank`) e o total de processos (`nprocs`). Sem isso, nenhuma comunicação é possível.

### 2.2. Topologia 2D — Organizando os processos em grid

```c
grid_procs_x = (int)sqrt(nprocs);   // Tenta decomposição quadrada
grid_procs_y = nprocs / grid_procs_x;
```

Os processos são organizados em um **grid 2D de processos**. Com 4 processos, temos um grid 2x2:

```
┌──────────┬──────────┐
│ rank=0   │ rank=1   │
│ pos(0,0) │ pos(1,0) │
├──────────┼──────────┤
│ rank=2   │ rank=3   │
│ pos(0,1) │ pos(1,1) │
└──────────┴──────────┘
```

> **Por que 2D?** O grid da simulação é 2D, então uma decomposição 2D dos processos minimiza a quantidade de borda compartilhada (e portanto a comunicação necessária).

### 2.3. Configuração do OpenMP

```c
omp_set_num_threads(4);
```

Cada processo MPI usará 4 **threads OpenMP** nas regiões paralelas. Isso dá um total de `4 processos × 4 threads = 16 unidades de execução`.

```
Processo MPI 0          Processo MPI 1
├── Thread 0            ├── Thread 0
├── Thread 1            ├── Thread 1
├── Thread 2            ├── Thread 2
└── Thread 3            └── Thread 3

Processo MPI 2          Processo MPI 3
├── Thread 0            ├── Thread 0
├── Thread 1            ├── Thread 1
├── Thread 2            ├── Thread 2
└── Thread 3            └── Thread 3
```

---

## 3. Particionamento do Grid (Decomposição de Domínio)

O grid global (512×512 células) é dividido entre os processos:

```c
grid->local_w = 512 / 2 = 256;  // Largura do subgrid
grid->local_h = 512 / 2 = 256;  // Altura do subgrid
```

Cada processo recebe um **subgrid de 256×256 células**:

```
Grid Global 512×512:
┌────────────────────┬────────────────────┐
│ Proc 0             │ Proc 1             │
│ offset(0,0)        │ offset(256,0)      │
│ 256×256 células    │ 256×256 células    │
│                    │                    │
├────────────────────┼────────────────────┤
│ Proc 2             │ Proc 3             │
│ offset(0,256)      │ offset(256,256)    │
│ 256×256 células    │ 256×256 células    │
│                    │                    │
└────────────────────┴────────────────────┘
```

Cada processo **também aloca um halo** (borda extra) para armazenar cópias das células dos vizinhos.

---

## 4. Inicialização do Grid e dos Agentes

### Grid Local

Cada processo inicializa **apenas suas** 256×256 células:
- **Tipo**: ALDEIA (5%), PESCA (20%), COLETA (25%), ROÇADO (35%), INTERDITADA (15%)
- **Recurso**: valor inicial baseado no tipo (ex: ALDEIA=100, PESCA=80)
- **Acessibilidade**: depende do tipo e da estação

### Agentes

Os 1000 agentes são distribuídos uniformemente: ~250 por processo. Cada agente recebe uma posição aleatória dentro do subgrid do seu processo e energia inicial entre 100 e 149.

---

## 5. Loop Principal (100 ciclos)

Este é o coração da simulação. Cada ciclo executa 7 fases em sequência. Abaixo detalhamos cada uma:

```
╔══════════════════════════════════════════════════════════════╗
║  CICLO t                                                     ║
║                                                              ║
║  ┌─────────────────────────────────────────────────────────┐ ║
║  │ Fase 1: Atualizar Estação         [MPI_Bcast]          │ ║
║  └─────────────────────────────────────────────────────────┘ ║
║                          │                                   ║
║  ┌─────────────────────────────────────────────────────────┐ ║
║  │ Fase 2: Troca de Halo             [MPI_Sendrecv]        │ ║
║  └─────────────────────────────────────────────────────────┘ ║
║                          │                                   ║
║  ┌─────────────────────────────────────────────────────────┐ ║
║  │ Fase 3: Processar Agentes         [OpenMP parallel+for] │ ║
║  └─────────────────────────────────────────────────────────┘ ║
║                          │                                   ║
║  ┌─────────────────────────────────────────────────────────┐ ║
║  │ Fase 4: Migrar Agentes            [MPI_Alltoallv]       │ ║
║  └─────────────────────────────────────────────────────────┘ ║
║                          │                                   ║
║  ┌─────────────────────────────────────────────────────────┐ ║
║  │ Fase 5: Atualizar Grid            [OpenMP collapse(2)]  │ ║
║  └─────────────────────────────────────────────────────────┘ ║
║                          │                                   ║
║  ┌─────────────────────────────────────────────────────────┐ ║
║  │ Fase 6: Métricas Globais          [MPI_Allreduce]       │ ║
║  └─────────────────────────────────────────────────────────┘ ║
║                          │                                   ║
║  ┌─────────────────────────────────────────────────────────┐ ║
║  │ Fase 7: Sincronização             [MPI_Barrier]         │ ║
║  └─────────────────────────────────────────────────────────┘ ║
╚══════════════════════════════════════════════════════════════╝
```

---

### Fase 1 — Atualizar Estação (`MPI_Bcast`)

A cada 10 ciclos, a estação muda (SECA ↔ CHEIA).

**Quem decide?** Apenas o processo 0 (o "líder").

**Como todos ficam sabendo?** Via `MPI_Bcast` (broadcast):

```
Processo 0 decide: estação = CHEIA
    │
    ├──broadcast──→ Processo 1: estação = CHEIA ✓
    ├──broadcast──→ Processo 2: estação = CHEIA ✓
    └──broadcast──→ Processo 3: estação = CHEIA ✓
```

**Por que MPI_Bcast?** Porque a decisão é tomada em UM processo, mas TODOS precisam da informação para atualizar acessibilidade e regeneração de forma **consistente**. O broadcast usa internamente uma árvore de comunicação (log₂(P) passos), sendo mais eficiente que P mensagens individuais.

---

### Fase 2 — Troca de Halo (`MPI_Sendrecv`)

Cada processo envia suas células de borda para os vizinhos e recebe as bordas deles.

```
Exemplo: troca entre Proc 0 (norte) e Proc 2 (sul):

Proc 0:                         Proc 2:
┌──────────────────┐           ┌──────────────────┐
│                  │           │ halo[0] ← recebe │ ← última linha do Proc 0
│                  │           ├──────────────────┤
│ última linha ████│──envio──→│ primeira linha    │
└──────────────────┘           │                  │
│ halo[H+1] ← recebe│ ←────────│                  │
├──────────────────┤           └──────────────────┘
                      ←─envio──│ primeira linha ██│
```

`MPI_Sendrecv` é usado porque envia e recebe **na mesma chamada**, evitando deadlocks (onde ambos os processos ficariam esperando o outro).

**Por que é necessário?** Agentes na borda do subgrid do Proc 0 precisam "enxergar" as células do Proc 2 para decidir seu movimento. Como os processos têm memórias separadas, é preciso copiar essas células via rede.

---

### Fase 3 — Processar Agentes (`OpenMP parallel` + `omp for`)

Esta é a fase mais intensiva computacionalmente. Cada processo percorre seus agentes locais **em paralelo** usando OpenMP.

**Distribuição do trabalho entre threads:**

```
Processo 0 tem 250 agentes:

Thread 0: processa agentes [0..62]      ─┐
Thread 1: processa agentes [63..124]     │ Execução
Thread 2: processa agentes [125..186]    │ SIMULTÂNEA
Thread 3: processa agentes [187..249]   ─┘
```

**O que cada thread faz para cada agente:**

```
Para cada agente i (em paralelo):
  1. Calcular carga sintética (custo proporcional ao recurso da célula)
  2. Decidir movimento (avaliar vizinhança 8-conectada)
  3. Consumir recurso da célula  ← usa #pragma omp atomic
  4. Atualizar energia do agente
  5. Classificar: ficou local ou migra para outro processo?
     └── Se local: guarda no buffer privado da thread
     └── Se migra: guarda no buffer de envio (privado da thread)
```

**Sincronização OpenMP usada:**

| Diretiva | Onde | Por quê |
|---|---|---|
| `#pragma omp parallel` | Início da função | Cria as threads |
| `#pragma omp for` | Loop de agentes | Divide iterações entre threads |
| `#pragma omp atomic` | `cel->consumo_acumulado += consumo` | Vários agentes podem estar na mesma célula; atomic evita race condition |
| `#pragma omp critical` | Consolidação dos buffers | Copia buffers privados para o compartilhado, uma thread por vez |

**Padrão "buffers privados + consolidação crítica":**

```
DURANTE o loop (paralelo, sem conflito):
  Thread 0 → buffer_privado_0: [agente A, agente B, ...]
  Thread 1 → buffer_privado_1: [agente C, agente D, ...]
  Thread 2 → buffer_privado_2: [agente E, ...]
  Thread 3 → buffer_privado_3: [agente F, agente G, ...]

APÓS o loop (critical, uma thread por vez):
  buffer_compartilhado: [A, B, C, D, E, F, G, ...]
```

Este padrão evita locks durante o loop (alto desempenho) e consolida de forma segura ao final.

---

### Fase 4 — Migrar Agentes (`MPI_Alltoall` + `MPI_Alltoallv`)

Agentes que se moveram para fora do subgrid local precisam ser transferidos via MPI.

**Passo 1 — `MPI_Alltoall` (trocar contagens):**

Cada processo informa a todos quantos agentes vai enviar:

```
              Para P0  Para P1  Para P2  Para P3
Proc 0 envia: [  0   ,   3   ,   1   ,   0  ]
Proc 1 envia: [  2   ,   0   ,   0   ,   1  ]
Proc 2 envia: [  0   ,   1   ,   0   ,   2  ]
Proc 3 envia: [  1   ,   0   ,   0   ,   0  ]
                                │
                        MPI_Alltoall
                                │
                                ▼
              De P0    De P1    De P2    De P3
Proc 0 recebe: [  0  ,   2   ,   0   ,   1  ] → total: 3 agentes chegando
Proc 1 recebe: [  3  ,   0   ,   1   ,   0  ] → total: 4 agentes chegando
...
```

**Passo 2 — `MPI_Alltoallv` (trocar agentes):**

Com as contagens conhecidas, cada processo envia os dados (structs Agente) para os destinos corretos. O "v" (variable) indica que cada par pode trocar quantidades diferentes.

**Passo 3 — Incorporação:**

Os agentes recebidos são adicionados à lista local do processo.

```
Antes: Proc 1 tinha 248 agentes locais
Recebe: 4 novos agentes via MPI
Envia: 2 agentes via MPI
Depois: Proc 1 tem 248 - 2 + 4 = 250 agentes locais
(o total GLOBAL permanece 1000 — conservação de agentes)
```

---

### Fase 5 — Atualizar Grid (`OpenMP parallel for collapse(2)`)

Cada célula do subgrid é atualizada (regeneração − consumo):

```c
#pragma omp parallel for collapse(2)
for (i = 0..255)
    for (j = 0..255)
        cel.recurso += regeneração − consumo
```

**`collapse(2)` transforma os 2 loops em 1:**

```
Sem collapse: distribui 256 linhas entre 4 threads = 64 linhas/thread
Com collapse: distribui 65536 células entre 4 threads = 16384 células/thread
```

Isso dá uma distribuição mais granular e uniforme. Não precisa de `atomic` nem `critical` porque **cada iteração acessa uma célula diferente** — sem conflito.

---

### Fase 6 — Métricas Globais (`MPI_Allreduce`)

Cada processo calcula somas locais; `MPI_Allreduce` as combina:

```
                 Energia local    Recurso local
Proc 0:          35000.0          4500000.0
Proc 1:          32000.0          4600000.0
Proc 2:          31000.0          4400000.0
Proc 3:          33000.0          4500000.0
                    │                  │
            MPI_Allreduce(SUM)   MPI_Allreduce(SUM)
                    │                  │
                    ▼                  ▼
TODOS recebem:  131000.0         18000000.0

Proc 0 imprime: "Energia média = 131000/1000 = 131.0"
```

**Por que Allreduce (e não Reduce)?** `MPI_Reduce` envia o resultado para um único processo. `MPI_Allreduce` distribui para todos. Usa uma árvore binária interna (log₂(P) passos), sendo muito eficiente.

---

### Fase 7 — Barreira (`MPI_Barrier`)

```c
MPI_Barrier(MPI_COMM_WORLD);
```

Todos os processos **esperam** até que o último termine o ciclo. Só então prosseguem para o próximo ciclo.

**Por que é necessário?** Sem a barreira, um processo rápido poderia iniciar o ciclo `t+1` (fazendo troca de halo) enquanto um processo lento ainda está no ciclo `t` (atualizando grid). Isso causaria inconsistências graves nos dados trocados.

Este modelo (computar → comunicar → barreira) é chamado **BSP (Bulk Synchronous Parallel)**.

---

## 6. Finalização

Após todos os ciclos:

```c
free(agentes);              // Libera memória dos agentes
liberar_grid_local(&grid);  // Libera memória do subgrid
MPI_Finalize();             // Encerra o ambiente MPI
```

`MPI_Finalize()` é a contrapartida do `MPI_Init()` — encerra toda a infraestrutura de comunicação.

---

## 7. Resumo das Primitivas MPI e OpenMP Usadas

### MPI (comunicação entre processos)

| Primitiva | Fase | Tipo | Propósito |
|---|---|---|---|
| `MPI_Init` | Inicialização | Setup | Ativar subsistema MPI |
| `MPI_Comm_rank/size` | Inicialização | Setup | Identificar processo e total |
| `MPI_Bcast` | Estação | Coletiva 1→N | Distribuir decisão do líder para todos |
| `MPI_Sendrecv` | Halo | Ponto-a-ponto | Trocar bordas com vizinhos diretos |
| `MPI_Alltoall` | Migração | Coletiva N→N | Trocar contagens de agentes |
| `MPI_Alltoallv` | Migração | Coletiva N→N | Trocar dados de agentes (tamanhos variáveis) |
| `MPI_Allreduce` | Métricas | Coletiva N→N | Somar valores locais e distribuir resultado |
| `MPI_Barrier` | Sincronização | Coletiva | Garantir que todos terminaram o ciclo |
| `MPI_Finalize` | Encerramento | Setup | Desativar subsistema MPI |

### OpenMP (paralelismo dentro de cada processo)

| Diretiva | Fase | Propósito |
|---|---|---|
| `omp_set_num_threads()` | Inicialização | Definir número de threads por processo |
| `#pragma omp parallel` | Proc. agentes | Criar time de threads |
| `#pragma omp for` | Proc. agentes | Dividir loop de agentes entre threads |
| `#pragma omp atomic` | Proc. agentes | Proteger escrita concorrente em `consumo_acumulado` |
| `#pragma omp critical` | Proc. agentes | Consolidar buffers privados de forma segura |
| `#pragma omp parallel for collapse(2)` | Atualizar grid | Paralelizar loop 2D com distribuição uniforme |

---

## 8. Fluxo Temporal Completo (Diagrama)

```
TEMPO ─────────────────────────────────────────────────────────────────→

     MPI_Init    Particionar    Ciclo 0                  Ciclo 99
        │            │            │                          │
        ▼            ▼            ▼                          ▼
P0: [init]──[grid]──[halo│agents│migra│grid│metrics│barrier]──...──[Finalize]
P1: [init]──[grid]──[halo│agents│migra│grid│metrics│barrier]──...──[Finalize]
P2: [init]──[grid]──[halo│agents│migra│grid│metrics│barrier]──...──[Finalize]
P3: [init]──[grid]──[halo│agents│migra│grid│metrics│barrier]──...──[Finalize]
                         │       │     │         │       │
                        MPI    OpenMP  MPI     OpenMP   MPI
                     (Sendrecv)(par.) (A2Av) (collapse) (Allreduce)

Legenda:
  [halo]    = Troca de halo (MPI)
  [agents]  = Processamento de agentes (OpenMP)
  [migra]   = Migração de agentes (MPI)
  [grid]    = Atualização do grid (OpenMP)
  [metrics] = Métricas globais (MPI)
  [barrier] = Sincronização (MPI)
```

---

## 9. Interação MPI ↔ OpenMP

O programa segue uma regra fundamental: **comunicação MPI acontece FORA de regiões OpenMP**.

```
Região sequencial (1 thread):
  └── MPI_Sendrecv (troca de halo)

Região paralela (N threads):
  └── #pragma omp parallel for (processar agentes)

Região sequencial (1 thread):
  └── MPI_Alltoallv (migrar agentes)

Região paralela (N threads):
  └── #pragma omp parallel for collapse(2) (atualizar grid)

Região sequencial (1 thread):
  └── MPI_Allreduce (métricas)
  └── MPI_Barrier (sincronização)
```

**Por que essa separação?** O MPI, por padrão, é inicializado com `MPI_THREAD_SINGLE`, o que significa que apenas a thread principal pode fazer chamadas MPI. Chamar MPI de dentro de uma região `#pragma omp parallel` causaria comportamento indefinido. Essa alternância "OpenMP → MPI → OpenMP → MPI" é o padrão mais seguro e comum em aplicações híbridas.
