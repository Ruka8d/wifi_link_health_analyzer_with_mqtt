/**
 * @file rt_tasks.h
 * @brief Conjunto de tarefas de tempo real.
 *
 * Servidor aperiodico (polling) para o botao mais as tarefas periodicas de
 * aquisicao, analise, MQTT e display. Escalonamento Deadline Monotonic (menor
 * deadline -> maior prioridade).
 */
#ifndef MAIN_RT_TASKS_H_
#define MAIN_RT_TASKS_H_

#include "app_types.h"

/**
 * @brief Configura GPIOs (LEDs e ISR do botao), cria a fila e sobe as tarefas.
 *
 * Chamar uma vez, depois que a pilha de rede, as estatisticas e o MQTT ja
 * estiverem inicializados.
 *
 * @return true em caso de sucesso.
 */
bool RtTasksStart(void);

/**
 * @brief Modo de operacao atual (alternado pelo botao via servidor aperiodico).
 * @return Valor de ::SystemMode corrente.
 */
SystemMode RtTasksGetMode(void);

#endif  // MAIN_RT_TASKS_H_
