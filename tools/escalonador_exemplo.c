/*
 * escalonador_exemplo.c - Um escalonador preemptivo de prioridade fixa, DO ZERO,
 * para fins didaticos. Roda no PC (gcc), simula o tempo em "ticks" e imprime,
 * tick a tick, QUAL tarefa o escalonador escolheu executar. E exatamente a
 * DECISAO que o FreeRTOS toma no kernel (escolher a tarefa pronta de maior
 * prioridade), so que aqui voce ve o algoritmo inteiro em ~60 linhas.
 *
 * Compilar/rodar:
 *   gcc -O2 -o escalonador escalonador_exemplo.c && ./escalonador
 *   (Windows: gcc escalonador_exemplo.c -o escalonador.exe && escalonador.exe)
 *
 * Modelo: cada tarefa tem periodo T, tempo de computacao C (em ticks) e
 * prioridade. Prioridade = Deadline/Rate Monotonic (menor periodo -> maior
 * prioridade). 1 tick = 1 ms, como o FreeRTOS deste projeto (CONFIG_FREERTOS_HZ=1000).
 */
#include <stdio.h>
#include <stdbool.h>

typedef struct {
  const char *nome;
  int periodo;       // T_i: a cada quantos ticks uma nova ativacao (job) chega
  int computacao;    // C_i: quantos ticks de CPU cada job precisa
  int prioridade;    // maior numero = maior prioridade (como no FreeRTOS)
  // --- estado dinamico ---
  int restante;      // ticks de trabalho que faltam no job atual (0 = ocioso)
  int proxima_lib;   // proximo tick de liberacao (release) de um novo job
  int execucoes;     // contador (quantos ticks ja rodou no total)
  int deadlines_perdidos;
} Tarefa;

// Conjunto espelhando o projeto (valores de C ilustrativos). Prioridade segue
// DM: o servidor (T=20) tem a maior; o display (T=500) a menor.
static Tarefa tarefas[] = {
    {"servidor",  20,  2, 5, 0, 0, 0, 0},
    {"aquisicao", 50,  1, 4, 0, 0, 0, 0},
    {"analise",   50,  2, 3, 0, 0, 0, 0},
    {"mqtt",     200,  5, 2, 0, 0, 0, 0},
    {"display",  500,  3, 1, 0, 0, 0, 0},
};
#define N (int)(sizeof(tarefas) / sizeof(tarefas[0]))
#define TICKS 200  // simular 200 ms

int main(void) {
  printf("tick | tarefa em execucao  (preemptiva, prioridade fixa / DM)\n");
  printf("-----+--------------------------------------------------------\n");

  for (int t = 0; t < TICKS; t++) {
    // PASSO 1 - LIBERACAO: a cada tick, todo job cujo periodo venceu fica pronto.
    for (int i = 0; i < N; i++) {
      if (t >= tarefas[i].proxima_lib) {
        if (tarefas[i].restante > 0) {
          // job anterior nao terminou antes do novo chegar => deadline perdido
          tarefas[i].deadlines_perdidos++;
        }
        tarefas[i].restante = tarefas[i].computacao;  // novo job: recarrega C
        tarefas[i].proxima_lib += tarefas[i].periodo;  // agenda o proximo
      }
    }

    // PASSO 2 - SELECAO: escolhe a tarefa PRONTA (restante>0) de MAIOR prioridade.
    // E o coracao do escalonador (o que o FreeRTOS faz em vTaskSwitchContext).
    int escolhida = -1;
    for (int i = 0; i < N; i++) {
      if (tarefas[i].restante > 0) {
        if (escolhida < 0 || tarefas[i].prioridade > tarefas[escolhida].prioridade) {
          escolhida = i;
        }
      }
    }

    // PASSO 3 - EXECUCAO: roda a escolhida por 1 tick (as outras ficam preemptadas).
    if (escolhida >= 0) {
      tarefas[escolhida].restante--;
      tarefas[escolhida].execucoes++;
      printf("%4d | %s\n", t, tarefas[escolhida].nome);
    } else {
      printf("%4d | (ocioso)\n", t);  // nenhuma tarefa pronta: CPU livre
    }
  }

  // Resumo: utilizacao e periodo efetivo observado (igual ao relatorio na placa).
  printf("\nResumo (%d ticks):\n", TICKS);
  double U = 0.0;
  for (int i = 0; i < N; i++) {
    double Ui = (double)tarefas[i].computacao / tarefas[i].periodo;
    U += Ui;
    printf("  %-10s T=%3d C=%d prio=%d  U=%.3f  rodou=%d ticks  deadlines_perdidos=%d\n",
           tarefas[i].nome, tarefas[i].periodo, tarefas[i].computacao,
           tarefas[i].prioridade, Ui, tarefas[i].execucoes,
           tarefas[i].deadlines_perdidos);
  }
  printf("  Utilizacao total U = %.3f (limite de Liu&Layland p/ 5 tarefas ~ 0.743)\n", U);
  return 0;
}
