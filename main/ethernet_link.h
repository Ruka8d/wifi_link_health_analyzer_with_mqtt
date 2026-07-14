/**
 * @file ethernet_link.h
 * @brief Bring-up do Ethernet SPI WIZnet W5500 como sniffer da rede cabeada.
 *
 * Requer que esp_netif_init() e esp_event_loop_create_default() ja tenham sido
 * chamados (feito uma vez em app_main). No modo Sniffer/Ethernet o W5500 captura
 * os quadros do enlace cabeado (o uplink MQTT continua pelo WiFi). Em rede
 * comutada (switch) so chegam broadcast/multicast e o trafego proprio.
 */
#ifndef MAIN_ETHERNET_LINK_H_
#define MAIN_ETHERNET_LINK_H_

#include <stdbool.h>

#include "esp_netif.h"

/**
 * @brief Inicializa barramento SPI, MAC/PHY do W5500, o netif e o driver.
 *
 * Best-effort: retorna false (sem abortar) se o modulo estiver ausente ou se
 * qualquer etapa falhar, de modo que o restante do sistema continue rodando.
 *
 * @return true se a inicializacao foi concluida; false caso contrario.
 */
bool EthernetLinkInit(void);

/**
 * @brief Indica se o enlace fisico (PHY) esta ativo.
 * @return true quando o link esta up.
 */
bool EthernetLinkIsConnected(void);

/**
 * @brief Indica se um endereco IPv4 (DHCP) foi atribuido.
 * @return true apos obter IP.
 * @note No uso como sniffer os quadros sao interceptados antes da pilha TCP/IP,
 *       entao normalmente nao ha DHCP/IP.
 */
bool EthernetLinkHasIp(void);

/**
 * @brief Liga/desliga a analise dos quadros recebidos pelo W5500.
 *
 * Quando ligada (modo Sniffer/Ethernet), cada quadro vira um FrameRecord e segue
 * para o mesmo pipeline de analise; quando desligada, os quadros sao descartados.
 *
 * @param enabled true para capturar/analisar a rede cabeada.
 */
void EthernetLinkSetCaptureEnabled(bool enabled);

/**
 * @brief Copia o MAC atribuido ao W5500 (6 bytes) para @p out.
 *
 * Todo zeros se o W5500 nao foi inicializado (modulo ausente). O W5500 e sniffer
 * e nao tem IP proprio.
 */
void EthernetLinkGetMac(uint8_t out[6]);

/**
 * @brief Handle do netif Ethernet, para tornar o W5500 a rota default do uplink
 *        no modo Sniffer+Ethernet.
 * @return Ponteiro do netif, ou NULL antes de um EthernetLinkInit() bem-sucedido.
 */
esp_netif_t *EthernetLinkGetNetif(void);

#endif  // MAIN_ETHERNET_LINK_H_
