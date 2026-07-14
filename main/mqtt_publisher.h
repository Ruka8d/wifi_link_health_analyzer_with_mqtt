/**
 * @file mqtt_publisher.h
 * @brief Cliente MQTT que publica as estatisticas de enlace como JSON.
 */
#ifndef MAIN_MQTT_PUBLISHER_H_
#define MAIN_MQTT_PUBLISHER_H_

#include <stdbool.h>

#include "app_types.h"

/**
 * @brief Inicializa e inicia o cliente MQTT (conecta a ::MQTT_BROKER_URI).
 *
 * O cliente reconecta automaticamente assim que o uplink de rede sobe. Usa TLS
 * (verificacao por bundle de CAs) e autenticacao usuario/senha.
 */
void MqttPublisherInit(void);

/**
 * @brief Indica se a conexao com o broker esta estabelecida.
 * @return true quando conectado.
 */
bool MqttPublisherIsConnected(void);

/**
 * @brief Forca o cliente a derrubar a sessao e reconectar.
 *
 * Abre uma nova conexao TCP/TLS pela interface de rede default atual. Usado
 * quando o modo de operacao troca o uplink MQTT entre WiFi e o W5500.
 */
void MqttPublisherReconnect(void);

/**
 * @brief Publica um JSON com o modo e as estatisticas atuais em ::MQTT_TOPIC.
 *
 * Nao faz nada se o cliente nao estiver conectado.
 *
 * @param mode Modo de operacao corrente (vira o campo "mode" do JSON).
 * @param stats Snapshot das estatisticas a publicar.
 */
void MqttPublisherPublishStats(SystemMode mode, const LinkStats *stats);

#endif  // MAIN_MQTT_PUBLISHER_H_
