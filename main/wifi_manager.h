/**
 * @file wifi_manager.h
 * @brief Gerencia do radio WiFi: conexao STA opcional e sniffer 802.11.
 *
 * Escopo: analise de enlace autorizada. O callback promiscuo le o bloco de
 * controle do radio (RSSI, piso de ruido, canal, tamanho), a classe do quadro,
 * o MAC do transmissor e um IPv4 origem/destino best-effort para quadros de
 * dados. Nao decodifica o restante do payload.
 */
#ifndef MAIN_WIFI_MANAGER_H_
#define MAIN_WIFI_MANAGER_H_

#include <stdbool.h>
#include <stdint.h>

#include "esp_netif.h"

/**
 * @brief Inicializa o driver WiFi e o filtro/callback promiscuo.
 *
 * A captura comeca desabilitada. Requer esp_netif_init() e o event loop padrao
 * previamente criados.
 *
 * @param connect_sta Se true, o radio tambem associa ao AP definido em
 *        app_config.h (usado como uplink MQTT); se false, o radio fica em modo
 *        NULL, parado em ::SNIFFER_FIXED_CHANNEL, dedicado a captura.
 * @return true em caso de sucesso.
 */
bool WifiManagerInit(bool connect_sta);

/**
 * @brief Habilita/desabilita a captura promiscua em runtime (troca de modo).
 * @param enabled true para ligar a captura.
 */
void WifiManagerSetSnifferEnabled(bool enabled);

/**
 * @brief Canal primario em que o radio esta sintonizado no momento.
 * @return Numero do canal (0 em caso de erro).
 */
uint8_t WifiManagerGetChannel(void);

/**
 * @brief Indica se o STA ja possui endereco IPv4.
 * @return true apos o STA receber IP (so faz sentido com connect_sta).
 */
bool WifiManagerHasIp(void);

/**
 * @brief Handle do netif do STA, para tornar o WiFi a rota default do uplink.
 * @return Ponteiro do netif STA, ou NULL se o radio iniciou em modo sniffer-only.
 */
esp_netif_t *WifiManagerGetNetif(void);

/** @brief Copia o MAC do STA (6 bytes) para @p out (identidade do no). */
void WifiManagerGetMac(uint8_t out[6]);

/** @brief String do IP do STA ("192.168.x.y", ou "-" se sem IP). */
const char *WifiManagerGetIpStr(void);

#endif  // MAIN_WIFI_MANAGER_H_
