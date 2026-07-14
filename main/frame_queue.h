/**
 * @file frame_queue.h
 * @brief Fila limitada e thread-safe de metadados de quadros.
 *
 * Conecta os produtores (callback promiscuo ou simulador) a tarefa de analise.
 * Um buffer limitado com push nao-bloqueante e um contador de descartes e a
 * defesa de tempo real padrao contra produtores em rajada: preserva a cadencia
 * de todas as tarefas e transforma sobrecarga em uma estatistica mensuravel, em
 * vez de uma perda de deadline ou crescimento ilimitado de memoria.
 */
#ifndef MAIN_FRAME_QUEUE_H_
#define MAIN_FRAME_QUEUE_H_

#include "app_types.h"
#include "freertos/FreeRTOS.h"

/**
 * @brief Cria a fila interna. Chamar uma vez na inicializacao.
 * @return true em caso de sucesso.
 */
bool FrameQueueInit(void);

/**
 * @brief Insere um registro na fila (nao-bloqueante).
 *
 * Seguro para chamar a partir do callback promiscuo do WiFi (contexto de
 * tarefa). Se a fila estiver cheia, descarta o registro e incrementa o contador
 * de descartes em vez de bloquear.
 *
 * @param record Metadados do quadro a enfileirar (copiado por valor).
 * @return true se enfileirado; false se a fila estava cheia.
 */
bool FrameQueuePush(const FrameRecord *record);

/**
 * @brief Remove um registro da fila (nao-bloqueante).
 * @param[out] out Destino do registro removido.
 * @return true se um registro foi retornado; false se a fila estava vazia.
 */
bool FrameQueuePop(FrameRecord *out);

/**
 * @brief Total de registros descartados por fila cheia desde o boot.
 * @return Contagem acumulada de descartes (indicador de sobrecarga).
 */
uint32_t FrameQueueDroppedCount(void);

#endif  // MAIN_FRAME_QUEUE_H_
