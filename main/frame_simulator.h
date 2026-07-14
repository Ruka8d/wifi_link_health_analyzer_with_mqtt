/**
 * @file frame_simulator.h
 * @brief Gerador de quadros sinteticos usado no modo SIMULADOR.
 *
 * Permite exercitar todo o pipeline (fila -> analise -> estatisticas -> MQTT ->
 * dashboard) sem nenhuma atividade de RF, util para demonstracao e testes.
 */
#ifndef MAIN_FRAME_SIMULATOR_H_
#define MAIN_FRAME_SIMULATOR_H_

#include "app_types.h"

/**
 * @brief Preenche @p record com um quadro aleatorio plausivel.
 *
 * Varia RSSI, piso de ruido, canal, tamanho e classe do quadro, com uma fracao
 * de erros de FCS e um par de IPs ocasional em quadros de dados.
 *
 * @param[out] record Registro a preencher.
 */
void FrameSimulatorGenerate(FrameRecord *record);

#endif  // MAIN_FRAME_SIMULATOR_H_
