/**
 * @file network_stats.h
 * @brief Estatisticas agregadas de saude do enlace, com acesso serializado.
 *
 * A tarefa de analise escreve; as tarefas de MQTT e de display leem. Todo
 * acesso e serializado por um mutex interno (mutexes do FreeRTOS implementam
 * heranca de prioridade, limitando a inversao de prioridade).
 */
#ifndef MAIN_NETWORK_STATS_H_
#define MAIN_NETWORK_STATS_H_

#include "app_types.h"

/**
 * @brief Cria o mutex interno. Chamar uma vez antes de qualquer outra funcao.
 * @return true em caso de sucesso.
 */
bool NetworkStatsInit(void);

/**
 * @brief Zera todos os contadores (usado quando o modo de operacao muda).
 */
void NetworkStatsReset(void);

/**
 * @brief Incorpora um quadro analisado nas estatisticas correntes.
 * @param frame Registro do quadro a contabilizar.
 */
void NetworkStatsRecordFrame(const FrameRecord *frame);

/**
 * @brief Copia um snapshot consistente das estatisticas atuais para @p out.
 *
 * Tambem atualiza os campos derivados (frames_per_sec, dropped_records).
 *
 * @param[out] out Destino do snapshot.
 */
void NetworkStatsGetSnapshot(LinkStats *out);

#endif  // MAIN_NETWORK_STATS_H_
