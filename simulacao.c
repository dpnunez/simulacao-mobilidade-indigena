/**
 * Simulação Distribuída e Paralela de Território Indígena
 * Modelo Híbrido MPI + OpenMP
 *
 * Implementa simulação de grupos familiares se deslocando em território
 * modelado como grid 2D com distribuição espacial usando MPI e paralelismo
 * intra-processo com OpenMP.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <mpi.h>
#include <omp.h>

#define SEED_BASE 42
#define MAX_CARGA_SINTETICA 10000

// Tipos de célula
typedef enum {
    ALDEIA,
    PESCA,
    COLETA,
    ROCADO,
    INTERDITADA
} TipoCelula;

// Estações
typedef enum {
    SECA,
    CHEIA
} Estacao;

// Estrutura de célula do grid
typedef struct {
    TipoCelula tipo;
    double recurso;
    int acessivel;
    double consumo_acumulado;
} Celula;

// Estrutura de agente (grupo familiar)
typedef struct {
    int x, y;           // Posição no grid GLOBAL
    double energia;
} Agente;

// Estrutura do grid local
typedef struct {
    int local_w, local_h;   // Dimensões do subgrid local
    int offset_x, offset_y; // Offset no grid global
    Celula **celulas;       // Matriz de células locais
    Celula **halo;          // Células de halo (bordas dos vizinhos)
} GridLocal;

// Parâmetros da simulação
typedef struct {
    int W, H;               // Dimensões globais
    int T;                  // Número de ciclos
    int S;                  // Tamanho do ciclo sazonal
    int N_agents;           // Número total de agentes
    int num_threads;        // Número de threads OpenMP
} ParametrosSimulacao;

// Variáveis globais MPI
int rank, nprocs;
int grid_procs_x, grid_procs_y;  // Decomposição do grid em processos
int my_grid_x, my_grid_y;        // Posição do processo no grid de processos
int global_local_w, global_local_h;  // Dimensões de cada subgrid (global para cálculos)

// Protótipos de funções
void inicializar_mpi(int argc, char **argv);
void particionar_grid(ParametrosSimulacao params, GridLocal *grid);
void inicializar_grid_local(GridLocal *grid, Estacao estacao);
void liberar_grid_local(GridLocal *grid);
TipoCelula determinar_tipo_celula(int gx, int gy);
double determinar_recurso_inicial(TipoCelula tipo);
int determinar_acessibilidade(TipoCelula tipo, Estacao estacao);
void inicializar_agentes(Agente **agentes, int *num_agentes_local,
                         ParametrosSimulacao params, GridLocal grid);
void troca_halo(GridLocal *grid);
void processar_agentes(Agente **agentes, int *num_agentes_local,
                      GridLocal *grid, Estacao estacao,
                      Agente ***buffers_envio, int **tamanhos_envio);
void executar_carga_sintetica(double recurso);
void decidir_movimento(Agente *a, GridLocal *grid, Estacao estacao, int *dest_x, int *dest_y);
void migrar_agentes(Agente **agentes, int *num_agentes_local,
                   Agente **buffers_envio, int *tamanhos_envio);
void atualizar_grid(GridLocal *grid, Estacao estacao);
void calcular_metricas(Agente *agentes, int num_agentes_local, GridLocal grid, int ciclo);
int coord_global_para_processo(int gx, int gy, int *px, int *py);
int eh_coordenada_local(GridLocal grid, int gx, int gy);

/**
 * Função principal
 */
int main(int argc, char **argv) {
    ParametrosSimulacao params;
    GridLocal grid;
    Agente *agentes = NULL;
    int num_agentes_local = 0;
    Estacao estacao = SECA;

    // Inicializar MPI
    inicializar_mpi(argc, argv);

    // Parâmetros padrão (podem ser lidos de arquivo ou linha de comando)
    params.W = 512;
    params.H = 512;
    params.T = 100;
    params.S = 10;
    params.N_agents = 1000;
    params.num_threads = 4;

    // Configurar OpenMP
    omp_set_num_threads(params.num_threads);

    if (rank == 0) {
        printf("=== Simulação de Território Indígena ===\n");
        printf("Grid global: %dx%d\n", params.W, params.H);
        printf("Ciclos: %d (sazonalidade a cada %d ciclos)\n", params.T, params.S);
        printf("Agentes: %d\n", params.N_agents);
        printf("Processos MPI: %d\n", nprocs);
        printf("Threads OpenMP por processo: %d\n", params.num_threads);
        printf("=======================================\n\n");
    }

    // Particionar o grid entre processos
    particionar_grid(params, &grid);

    // Inicializar grid local
    inicializar_grid_local(&grid, estacao);

    // Inicializar agentes
    inicializar_agentes(&agentes, &num_agentes_local, params, grid);

    if (rank == 0) {
        printf("Iniciando simulação...\n");
    }

    // Loop principal da simulação
    for (int t = 0; t < params.T; t++) {

        // 5.1) Atualizar estação (se aplicável) - PDF linha 31-34
        if (t > 0 && t % params.S == 0) {
            if (rank == 0) {
                estacao = (estacao == SECA) ? CHEIA : SECA;
                printf("Ciclo %d: Mudança de estação -> %s\n", t,
                       estacao == SECA ? "SECA" : "CHEIA");
            }
            // Broadcast da estação para todos os processos (PDF linha 34)
            MPI_Bcast(&estacao, 1, MPI_INT, 0, MPI_COMM_WORLD);
        }

        // 5.2) Troca de halo do grid
        troca_halo(&grid);

        // 5.3) Processar agentes (OpenMP) e preparar migração
        Agente **buffers_envio = malloc(nprocs * sizeof(Agente*));
        int *tamanhos_envio = calloc(nprocs, sizeof(int));

        for (int i = 0; i < nprocs; i++) {
            buffers_envio[i] = malloc(num_agentes_local * sizeof(Agente));
        }

        processar_agentes(&agentes, &num_agentes_local, &grid, estacao,
                         &buffers_envio, &tamanhos_envio);

        // 5.4) Migrar agentes entre processos
        migrar_agentes(&agentes, &num_agentes_local, buffers_envio, tamanhos_envio);

        // Liberar buffers de envio
        for (int i = 0; i < nprocs; i++) {
            free(buffers_envio[i]);
        }
        free(buffers_envio);
        free(tamanhos_envio);

        // 5.5) Atualizar grid local (OpenMP)
        atualizar_grid(&grid, estacao);

        // 5.6) Métricas globais
        if (t % 10 == 0) {
            calcular_metricas(agentes, num_agentes_local, grid, t);
        }

        // 5.7) Sincronização
        MPI_Barrier(MPI_COMM_WORLD);
    }

    if (rank == 0) {
        printf("\nSimulação concluída.\n");
    }

    // Limpeza
    free(agentes);
    liberar_grid_local(&grid);

    MPI_Finalize();
    return 0;
}

/**
 * Inicializa MPI e determina topologia de processos
 */
void inicializar_mpi(int argc, char **argv) {
    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &nprocs);

    // Determinar decomposição do grid (aproximadamente quadrada)
    grid_procs_x = (int)sqrt(nprocs);
    while (nprocs % grid_procs_x != 0) {
        grid_procs_x--;
    }
    grid_procs_y = nprocs / grid_procs_x;

    // Determinar posição deste processo no grid
    my_grid_x = rank % grid_procs_x;
    my_grid_y = rank / grid_procs_x;
}

/**
 * Particiona o grid global entre processos MPI
 */
void particionar_grid(ParametrosSimulacao params, GridLocal *grid) {
    grid->local_w = params.W / grid_procs_x;
    grid->local_h = params.H / grid_procs_y;
    grid->offset_x = my_grid_x * grid->local_w;
    grid->offset_y = my_grid_y * grid->local_h;

    // Armazenar em variáveis globais para uso em outras funções
    global_local_w = grid->local_w;
    global_local_h = grid->local_h;

    // Alocar matriz de células locais
    grid->celulas = malloc(grid->local_h * sizeof(Celula*));
    for (int i = 0; i < grid->local_h; i++) {
        grid->celulas[i] = malloc(grid->local_w * sizeof(Celula));
    }

    // Alocar halo (bordas - simplificado, apenas para vizinhos diretos)
    grid->halo = malloc((grid->local_h + 2) * sizeof(Celula*));
    for (int i = 0; i < grid->local_h + 2; i++) {
        grid->halo[i] = malloc((grid->local_w + 2) * sizeof(Celula));
    }
}

/**
 * Inicializa o grid local de forma determinística
 */
void inicializar_grid_local(GridLocal *grid, Estacao estacao) {
    srand(SEED_BASE);

    for (int i = 0; i < grid->local_h; i++) {
        for (int j = 0; j < grid->local_w; j++) {
            int gx = grid->offset_x + j;
            int gy = grid->offset_y + i;

            grid->celulas[i][j].tipo = determinar_tipo_celula(gx, gy);
            grid->celulas[i][j].recurso = determinar_recurso_inicial(grid->celulas[i][j].tipo);
            grid->celulas[i][j].acessivel = determinar_acessibilidade(grid->celulas[i][j].tipo, estacao);
            grid->celulas[i][j].consumo_acumulado = 0.0;
        }
    }
}

/**
 * Libera memória do grid local
 */
void liberar_grid_local(GridLocal *grid) {
    for (int i = 0; i < grid->local_h; i++) {
        free(grid->celulas[i]);
    }
    free(grid->celulas);

    for (int i = 0; i < grid->local_h + 2; i++) {
        free(grid->halo[i]);
    }
    free(grid->halo);
}

/**
 * Determina o tipo de célula baseado em posição (determinístico)
 */
TipoCelula determinar_tipo_celula(int gx, int gy) {
    unsigned int hash = (gx * 73856093) ^ (gy * 19349663);
    int tipo = hash % 100;

    if (tipo < 5) return ALDEIA;
    if (tipo < 25) return PESCA;
    if (tipo < 50) return COLETA;
    if (tipo < 85) return ROCADO;
    return INTERDITADA;
}

/**
 * Determina recurso inicial baseado no tipo
 */
double determinar_recurso_inicial(TipoCelula tipo) {
    switch (tipo) {
        case ALDEIA: return 100.0;
        case PESCA: return 80.0;
        case COLETA: return 60.0;
        case ROCADO: return 90.0;
        case INTERDITADA: return 0.0;
        default: return 50.0;
    }
}

/**
 * Determina acessibilidade baseada no tipo e estação
 */
int determinar_acessibilidade(TipoCelula tipo, Estacao estacao) {
    if (tipo == INTERDITADA) return 0;
    if (tipo == PESCA && estacao == SECA) return 0;
    return 1;
}

/**
 * Inicializa agentes distribuídos pelo território
 */
void inicializar_agentes(Agente **agentes, int *num_agentes_local,
                        ParametrosSimulacao params, GridLocal grid) {
    srand(SEED_BASE + rank);

    // Distribuir agentes aproximadamente uniformemente
    int agentes_por_processo = params.N_agents / nprocs;
    if (rank < params.N_agents % nprocs) {
        agentes_por_processo++;
    }

    *num_agentes_local = agentes_por_processo;
    *agentes = malloc(agentes_por_processo * 2 * sizeof(Agente)); // 2x para migração

    for (int i = 0; i < agentes_por_processo; i++) {
        // Posição inicial no grid local
        (*agentes)[i].x = grid.offset_x + (rand() % grid.local_w);
        (*agentes)[i].y = grid.offset_y + (rand() % grid.local_h);
        (*agentes)[i].energia = 100.0 + (rand() % 50);
    }
}

/**
 * Troca de halo entre processos vizinhos (MPI)
 */
void troca_halo(GridLocal *grid) {
    // Simplificado: trocar apenas com vizinhos diretos (N, S, E, W)
    MPI_Status status;

    // Criar buffers para envio/recebimento
    Celula *buf_send = malloc(grid->local_w > grid->local_h ?
                             grid->local_w * sizeof(Celula) :
                             grid->local_h * sizeof(Celula));
    Celula *buf_recv = malloc(grid->local_w > grid->local_h ?
                             grid->local_w * sizeof(Celula) :
                             grid->local_h * sizeof(Celula));

    // Vizinho norte (my_grid_y - 1)
    if (my_grid_y > 0) {
        int vizinho = (my_grid_y - 1) * grid_procs_x + my_grid_x;
        memcpy(buf_send, grid->celulas[0], grid->local_w * sizeof(Celula));
        MPI_Sendrecv(buf_send, grid->local_w * sizeof(Celula), MPI_BYTE, vizinho, 0,
                    buf_recv, grid->local_w * sizeof(Celula), MPI_BYTE, vizinho, 1,
                    MPI_COMM_WORLD, &status);
        memcpy(grid->halo[0], buf_recv, grid->local_w * sizeof(Celula));
    }

    // Vizinho sul (my_grid_y + 1)
    if (my_grid_y < grid_procs_y - 1) {
        int vizinho = (my_grid_y + 1) * grid_procs_x + my_grid_x;
        memcpy(buf_send, grid->celulas[grid->local_h - 1], grid->local_w * sizeof(Celula));
        MPI_Sendrecv(buf_send, grid->local_w * sizeof(Celula), MPI_BYTE, vizinho, 1,
                    buf_recv, grid->local_w * sizeof(Celula), MPI_BYTE, vizinho, 0,
                    MPI_COMM_WORLD, &status);
        memcpy(grid->halo[grid->local_h + 1], buf_recv, grid->local_w * sizeof(Celula));
    }

    free(buf_send);
    free(buf_recv);
}

/**
 * Executa carga sintética proporcional ao recurso
 */
void executar_carga_sintetica(double recurso) {
    int custo = (int)(recurso * 10);
    if (custo > MAX_CARGA_SINTETICA) custo = MAX_CARGA_SINTETICA;

    volatile double x = 0.0;
    for (int c = custo; c >= 0; c--) {
        x += sqrt(c * 1.5) * 0.001;
    }
}

/**
 * Decide movimento do agente
 */
void decidir_movimento(Agente *a, GridLocal *grid, Estacao estacao __attribute__((unused)),
                       int *dest_x, int *dest_y) {
    int local_x = a->x - grid->offset_x;
    int local_y = a->y - grid->offset_y;

    // Se fora de limites locais, manter posição atual
    if (local_x < 0 || local_x >= grid->local_w ||
        local_y < 0 || local_y >= grid->local_h) {
        *dest_x = a->x;
        *dest_y = a->y;
        return;
    }

    double melhor_recurso = grid->celulas[local_y][local_x].recurso;
    *dest_x = a->x;
    *dest_y = a->y;

    // Avaliar células vizinhas (8-conectividade simplificada)
    for (int dy = -1; dy <= 1; dy++) {
        for (int dx = -1; dx <= 1; dx++) {
            int nx = local_x + dx;
            int ny = local_y + dy;

            if (nx >= 0 && nx < grid->local_w && ny >= 0 && ny < grid->local_h) {
                if (grid->celulas[ny][nx].acessivel &&
                    grid->celulas[ny][nx].recurso > melhor_recurso) {
                    melhor_recurso = grid->celulas[ny][nx].recurso;
                    *dest_x = grid->offset_x + nx;
                    *dest_y = grid->offset_y + ny;
                }
            }
        }
    }
}

/**
 * Processa agentes usando OpenMP
 * Conforme algoritmo do PDF (linhas 39-62)
 */
void processar_agentes(Agente **agentes, int *num_agentes_local,
                      GridLocal *grid, Estacao estacao,
                      Agente ***buffers_envio, int **tamanhos_envio) {

    Agente *agentes_local = *agentes;
    int count = *num_agentes_local;

    // Array temporário para novos agentes locais (após processamento)
    Agente *novos_agentes_locais = malloc(count * sizeof(Agente));
    int num_novos_locais = 0;

    #pragma omp parallel
    {
        // Buffers privados por thread (conforme PDF linha 41-42)
        Agente **buffers_envio_por_thread = malloc(nprocs * sizeof(Agente*));
        int *tamanhos_thread = calloc(nprocs, sizeof(int));
        Agente *lista_local_thread = malloc(count * sizeof(Agente));
        int num_local_thread = 0;

        // Alocar buffers para cada processo destino
        for (int p = 0; p < nprocs; p++) {
            buffers_envio_por_thread[p] = malloc(count * sizeof(Agente));
        }

        #pragma omp for
        for (int i = 0; i < count; i++) {
            Agente *a = &agentes_local[i];

            int local_x = a->x - grid->offset_x;
            int local_y = a->y - grid->offset_y;

            // Verificar se agente está em célula válida local
            if (local_x >= 0 && local_x < grid->local_w &&
                local_y >= 0 && local_y < grid->local_h) {

                Celula *cel = &grid->celulas[local_y][local_x];

                // Carga sintética proporcional ao recurso (PDF linha 49-50)
                executar_carga_sintetica(cel->recurso);

                // Decidir movimento (PDF linha 52)
                int dest_x, dest_y;
                decidir_movimento(a, grid, estacao, &dest_x, &dest_y);

                // Consumir recurso (PDF linha 55)
                double consumo = 1.0 + (a->energia * 0.01);
                #pragma omp atomic
                cel->consumo_acumulado += consumo;

                // Atualizar energia
                a->energia += (cel->recurso * 0.1) - consumo;
                if (a->energia < 0) a->energia = 0;

                // Atualizar posição
                a->x = dest_x;
                a->y = dest_y;

                // Classificar agente: local ou para migração (PDF linha 54-59)
                int px, py;
                if (coord_global_para_processo(dest_x, dest_y, &px, &py)) {
                    int dest_rank = py * grid_procs_x + px;

                    if (dest_rank == rank) {
                        // Destino é local (PDF linha 54-56)
                        lista_local_thread[num_local_thread++] = *a;
                    } else {
                        // Destino é outro processo (PDF linha 57-59)
                        buffers_envio_por_thread[dest_rank][tamanhos_thread[dest_rank]++] = *a;
                    }
                } else {
                    // Fora dos limites, manter local
                    lista_local_thread[num_local_thread++] = *a;
                }
            }
        }

        // Consolidar buffers de todas as threads (região crítica)
        #pragma omp critical
        {
            // Consolidar agentes locais
            memcpy(novos_agentes_locais + num_novos_locais,
                   lista_local_thread,
                   num_local_thread * sizeof(Agente));
            num_novos_locais += num_local_thread;

            // Consolidar buffers de envio
            for (int p = 0; p < nprocs; p++) {
                if (tamanhos_thread[p] > 0) {
                    memcpy((*buffers_envio)[p] + (*tamanhos_envio)[p],
                           buffers_envio_por_thread[p],
                           tamanhos_thread[p] * sizeof(Agente));
                    (*tamanhos_envio)[p] += tamanhos_thread[p];
                }
            }
        }

        // Liberar buffers da thread
        for (int p = 0; p < nprocs; p++) {
            free(buffers_envio_por_thread[p]);
        }
        free(buffers_envio_por_thread);
        free(tamanhos_thread);
        free(lista_local_thread);
    }

    // Substituir array de agentes locais
    free(*agentes);
    *agentes = novos_agentes_locais;
    *num_agentes_local = num_novos_locais;
}

/**
 * Migra agentes entre processos MPI
 * Conforme algoritmo do PDF (linhas 63-66)
 *
 * Nota: A classificação dos agentes já foi feita em processar_agentes()
 * Esta função apenas realiza a comunicação MPI
 */
void migrar_agentes(Agente **agentes, int *num_agentes_local,
                   Agente **buffers_envio, int *tamanhos_envio) {

    // Os buffers_envio já foram preenchidos em processar_agentes()
    // Agora apenas realizar a comunicação MPI

    // Calcular total de agentes a enviar
    int total_send = 0;
    for (int i = 0; i < nprocs; i++) {
        total_send += tamanhos_envio[i];
    }

    // Trocar contagens com todos os processos (PDF linha 64)
    int *recv_counts = malloc(nprocs * sizeof(int));
    MPI_Alltoall(tamanhos_envio, 1, MPI_INT, recv_counts, 1, MPI_INT, MPI_COMM_WORLD);

    // Calcular total de agentes a receber
    int total_recv = 0;
    for (int i = 0; i < nprocs; i++) {
        total_recv += recv_counts[i];
    }

    // Preparar deslocamentos para MPI_Alltoallv
    int *send_displs = malloc(nprocs * sizeof(int));
    int *recv_displs = malloc(nprocs * sizeof(int));
    send_displs[0] = 0;
    recv_displs[0] = 0;
    for (int i = 1; i < nprocs; i++) {
        send_displs[i] = send_displs[i-1] + tamanhos_envio[i-1];
        recv_displs[i] = recv_displs[i-1] + recv_counts[i-1];
    }

    // Consolidar buffers de envio em buffer contíguo
    Agente *send_buffer = malloc((total_send + 1) * sizeof(Agente));
    int offset = 0;
    for (int i = 0; i < nprocs; i++) {
        if (tamanhos_envio[i] > 0) {
            memcpy(send_buffer + offset, buffers_envio[i], tamanhos_envio[i] * sizeof(Agente));
            offset += tamanhos_envio[i];
        }
    }

    // Alocar buffer para receber agentes
    Agente *agentes_recebidos = malloc((total_recv + 1) * sizeof(Agente));

    // Trocar agentes entre processos (PDF linha 64-65)
    MPI_Alltoallv(send_buffer, tamanhos_envio, send_displs, MPI_BYTE,
                 agentes_recebidos, recv_counts, recv_displs, MPI_BYTE,
                 MPI_COMM_WORLD);

    // Atualizar lista local de agentes (PDF linha 66)
    // Os agentes locais já foram atualizados em processar_agentes()
    // Aqui apenas adicionamos os agentes recebidos
    int num_locais_atuais = *num_agentes_local;
    int novo_total = num_locais_atuais + total_recv;

    Agente *novo_array = malloc((novo_total + 10) * sizeof(Agente));

    // Copiar agentes locais atuais
    memcpy(novo_array, *agentes, num_locais_atuais * sizeof(Agente));

    // Adicionar agentes recebidos
    if (total_recv > 0) {
        memcpy(novo_array + num_locais_atuais, agentes_recebidos, total_recv * sizeof(Agente));
    }

    // Atualizar ponteiro e contador
    free(*agentes);
    *agentes = novo_array;
    *num_agentes_local = novo_total;

    // Liberar memória
    free(agentes_recebidos);
    free(send_buffer);
    free(recv_counts);
    free(send_displs);
    free(recv_displs);
}

/**
 * Atualiza grid usando OpenMP
 */
void atualizar_grid(GridLocal *grid, Estacao estacao) {
    #pragma omp parallel for collapse(2)
    for (int i = 0; i < grid->local_h; i++) {
        for (int j = 0; j < grid->local_w; j++) {
            Celula *cel = &grid->celulas[i][j];

            // Regeneração baseada na estação
            double taxa_regen = 0.0;
            if (estacao == CHEIA) {
                taxa_regen = (cel->tipo == PESCA) ? 5.0 : 2.0;
            } else {
                taxa_regen = (cel->tipo == ROCADO) ? 3.0 : 1.0;
            }

            // Atualizar recurso
            cel->recurso = cel->recurso + taxa_regen - cel->consumo_acumulado;
            if (cel->recurso < 0) cel->recurso = 0.0;
            if (cel->recurso > 150.0) cel->recurso = 150.0; // Limite máximo

            // Resetar consumo
            cel->consumo_acumulado = 0.0;

            // Atualizar acessibilidade
            cel->acessivel = determinar_acessibilidade(cel->tipo, estacao);
        }
    }
}

/**
 * Calcula métricas globais
 * Conforme PDF linha 75-76
 */
void calcular_metricas(Agente *agentes, int num_agentes_local, GridLocal grid, int ciclo) {
    double energia_local = 0.0;
    double recurso_local = 0.0;

    for (int i = 0; i < num_agentes_local; i++) {
        energia_local += agentes[i].energia;
    }

    for (int i = 0; i < grid.local_h; i++) {
        for (int j = 0; j < grid.local_w; j++) {
            recurso_local += grid.celulas[i][j].recurso;
        }
    }

    double energia_global, recurso_global;
    int agentes_global;

    // MPI_Allreduce conforme PDF linha 76
    MPI_Allreduce(&energia_local, &energia_global, 1, MPI_DOUBLE, MPI_SUM, MPI_COMM_WORLD);
    MPI_Allreduce(&recurso_local, &recurso_global, 1, MPI_DOUBLE, MPI_SUM, MPI_COMM_WORLD);
    MPI_Allreduce(&num_agentes_local, &agentes_global, 1, MPI_INT, MPI_SUM, MPI_COMM_WORLD);

    if (rank == 0) {
        printf("Ciclo %d: Agentes=%d, Energia média=%.2f, Recurso total=%.2f\n",
               ciclo, agentes_global,
               energia_global / agentes_global,
               recurso_global);
    }
}

/**
 * Converte coordenada global para processo responsável
 */
int coord_global_para_processo(int gx, int gy, int *px, int *py) {
    // Usar variáveis globais que armazenam dimensões do subgrid
    *px = gx / global_local_w;
    *py = gy / global_local_h;

    if (*px >= 0 && *px < grid_procs_x && *py >= 0 && *py < grid_procs_y) {
        return 1;
    }
    return 0;
}

/**
 * Verifica se coordenada global está no grid local
 */
int eh_coordenada_local(GridLocal grid, int gx, int gy) {
    return (gx >= grid.offset_x && gx < grid.offset_x + grid.local_w &&
            gy >= grid.offset_y && gy < grid.offset_y + grid.local_h);
}
