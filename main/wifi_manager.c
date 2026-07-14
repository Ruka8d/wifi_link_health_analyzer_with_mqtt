/**
 * @file wifi_manager.c
 * @brief Implementacao da gerencia WiFi: STA, captura promiscua e eventos.
 */
#include "wifi_manager.h"

#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "app_types.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "frame_queue.h"

static const char *kTag = "wifi_mgr";

static volatile bool g_has_ip = false;
static int g_retry = 0;
static bool g_connect_sta = true;  // false => radio dedicated to sniffing.
static esp_netif_t *g_sta_netif = NULL;  // STA interface (MQTT uplink route).
static uint8_t g_sta_mac[6] = {0};       // MAC do STA (identidade do no).
static char g_sta_ip[16] = "-";          // IP do STA, formatado (- se sem IP).

// --------------------------------------------------------------------------
// Promiscuous capture
// --------------------------------------------------------------------------
/**
 * @brief Extrai o MAC do transmissor e, em quadros de dados, o par de IPv4.
 *
 * Le o address 2 (transmissor) do cabecalho 802.11 e, para quadros de dados com
 * encapsulamento LLC/SNAP + IPv4, os IPs de origem/destino. Todas as leituras
 * sao limitadas pelo tamanho capturado; o conteudo do payload nao e decodificado
 * alem do cabecalho IP. Em redes WPA2 o payload e cifrado, entao os IPs nao sao
 * recuperados (has_ip permanece false).
 *
 * @param p Ponteiro para o inicio do quadro 802.11.
 * @param len Tamanho capturado (sig_len) em bytes.
 * @param[out] rec Registro a preencher (tx_mac, src_ip, dst_ip, has_ip).
 */
static void ParseAddresses(const uint8_t *p, uint16_t len, FrameRecord *rec) {
  if (len < 4) {
    return;  // Too short to hold a Frame Control field; tx_mac stays zeroed.
  }
  if (len >= 16) {
    memcpy(rec->tx_mac, p + 10, 6);  // address 2 = transmitter.
  }

  uint8_t ftype = (p[0] >> 2) & 0x3;
  uint8_t subtype = (p[0] >> 4) & 0xF;
  if (ftype != 2) {
    return;  // Only data frames carry IP traffic.
  }

  int hdr = 24;
  if ((p[1] & 0x03) == 0x03) hdr += 6;  // ToDS && FromDS -> address 4 present.
  if (subtype & 0x08) hdr += 2;         // QoS data subtype -> QoS Control field.

  if (len < hdr + 8 + 20) {
    return;  // Not enough bytes for LLC/SNAP + a minimal IPv4 header.
  }
  const uint8_t *llc = p + hdr;
  if (!(llc[0] == 0xAA && llc[1] == 0xAA && llc[2] == 0x03)) {
    return;  // Not an LLC/SNAP encapsulation.
  }
  uint16_t ethertype = (uint16_t)((llc[6] << 8) | llc[7]);
  if (ethertype != 0x0800) {
    return;  // Not IPv4.
  }
  const uint8_t *ip = p + hdr + 8;
  if ((ip[0] >> 4) != 4) {
    return;
  }
  rec->src_ip = ((uint32_t)ip[12] << 24) | ((uint32_t)ip[13] << 16) |
                ((uint32_t)ip[14] << 8) | ip[15];
  rec->dst_ip = ((uint32_t)ip[16] << 24) | ((uint32_t)ip[17] << 16) |
                ((uint32_t)ip[18] << 8) | ip[19];
  rec->has_ip = true;
}

/**
 * @brief Callback do modo promiscuo: monta um FrameRecord e o enfileira.
 *
 * Le o bloco de controle do radio (RSSI, piso de ruido, canal, tamanho, estado
 * de FCS), a classe do quadro e os enderecos, e faz um push nao-bloqueante na
 * fila. Executa em contexto de tarefa do WiFi; mantem o trabalho minimo.
 *
 * @param buf Buffer wifi_promiscuous_pkt_t fornecido pelo driver.
 * @param type Tipo/classe do pacote (mgmt/ctrl/data/misc).
 */
static void PromiscuousRxCb(void *buf, wifi_promiscuous_pkt_type_t type) {
  if (type == WIFI_PKT_MISC) {
    return;  // Unclassified PHY events: ignore.
  }
  const wifi_promiscuous_pkt_t *pkt = (const wifi_promiscuous_pkt_t *)buf;
  const wifi_pkt_rx_ctrl_t *rx = &pkt->rx_ctrl;

  FrameRecord record = {
      .timestamp_us = (uint64_t)esp_timer_get_time(),
      .rssi = (int8_t)rx->rssi,
      .noise_floor = (int8_t)rx->noise_floor,
      .snr = (int8_t)(rx->rssi - rx->noise_floor),
      .channel = (uint8_t)rx->channel,
      .length = (uint16_t)rx->sig_len,
      .frame_class = (uint8_t)type,  // Matches FrameClass ordering.
      .fcs_error = (rx->rx_state != 0),
      .has_ip = false,
  };
  ParseAddresses(pkt->payload, (uint16_t)rx->sig_len, &record);
  FrameQueuePush(&record);
}

/** @brief Configura o filtro promiscuo (mgmt/ctrl/data/FCS-fail) e o callback. */
static void SetupPromiscuous(void) {
  wifi_promiscuous_filter_t filter = {
      .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT |
                     WIFI_PROMIS_FILTER_MASK_CTRL |
                     WIFI_PROMIS_FILTER_MASK_DATA |
                     WIFI_PROMIS_FILTER_MASK_FCSFAIL,
  };
  ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));
  ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(&PromiscuousRxCb));
}

// --------------------------------------------------------------------------
// STA events (WiFi uplink only)
// --------------------------------------------------------------------------
/**
 * @brief Tratador de eventos do WiFi (STA): conecta no start e reconecta na
 *        desconexao, ate ::WIFI_MAX_RETRY tentativas.
 */
static void WifiEventHandler(void *arg, esp_event_base_t base, int32_t id,
                             void *data) {
  (void)arg;
  (void)data;
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    g_has_ip = false;
    strcpy(g_sta_ip, "-");
    if (g_retry < WIFI_MAX_RETRY) {
      g_retry++;
      esp_wifi_connect();
      ESP_LOGI(kTag, "Reconectando ao AP (%d/%d)", g_retry, WIFI_MAX_RETRY);
    } else {
      ESP_LOGW(kTag, "Falha ao conectar ao AP");
    }
  }
}

/** @brief Tratador de IP_EVENT_STA_GOT_IP: marca o STA como tendo IP e loga. */
static void IpEventHandler(void *arg, esp_event_base_t base, int32_t id,
                           void *data) {
  (void)arg;
  (void)base;
  (void)id;
  const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)data;
  g_retry = 0;
  g_has_ip = true;
  snprintf(g_sta_ip, sizeof(g_sta_ip), IPSTR, IP2STR(&event->ip_info.ip));
  ESP_LOGI(kTag, "STA IP: %s", g_sta_ip);
}

// --------------------------------------------------------------------------
// Init
// --------------------------------------------------------------------------
bool WifiManagerInit(bool connect_sta) {
  g_connect_sta = connect_sta;
  if (connect_sta) {
    g_sta_netif = esp_netif_create_default_wifi_sta();
  }

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));
  ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

  if (connect_sta) {
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                               &WifiEventHandler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               &IpEventHandler, NULL));
    wifi_config_t wc = {0};
    strncpy((char *)wc.sta.ssid, WIFI_SSID, sizeof(wc.sta.ssid) - 1);
    strncpy((char *)wc.sta.password, WIFI_PASSWORD, sizeof(wc.sta.password) - 1);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
  } else {
    // Radio dedicated to sniffing: no association, fixed channel.
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_NULL));
  }

  ESP_ERROR_CHECK(esp_wifi_start());
  SetupPromiscuous();  // Callback installed; capture itself stays disabled.

  if (!connect_sta) {
    ESP_ERROR_CHECK(esp_wifi_set_channel(SNIFFER_FIXED_CHANNEL,
                                         WIFI_SECOND_CHAN_NONE));
  }

  if (esp_wifi_get_mac(WIFI_IF_STA, g_sta_mac) == ESP_OK) {
    ESP_LOGI(kTag, "WiFi STA MAC: %02x:%02x:%02x:%02x:%02x:%02x (IP via DHCP)",
             g_sta_mac[0], g_sta_mac[1], g_sta_mac[2], g_sta_mac[3], g_sta_mac[4],
             g_sta_mac[5]);
  }

  ESP_LOGI(kTag, "WiFi inicializado (uplink %s)",
           connect_sta ? "STA" : "Ethernet/sniffer dedicado");
  return true;
}

void WifiManagerSetSnifferEnabled(bool enabled) {
  ESP_ERROR_CHECK(esp_wifi_set_promiscuous(enabled));
  // With a dedicated radio (Ethernet uplink) re-assert the capture channel,
  // since there is no AP association to follow.
  if (enabled && !g_connect_sta) {
    esp_wifi_set_channel(SNIFFER_FIXED_CHANNEL, WIFI_SECOND_CHAN_NONE);
  }
  ESP_LOGI(kTag, "Sniffer %s", enabled ? "ligado" : "desligado");
}

uint8_t WifiManagerGetChannel(void) {
  uint8_t primary = 0;
  wifi_second_chan_t second = WIFI_SECOND_CHAN_NONE;
  if (esp_wifi_get_channel(&primary, &second) != ESP_OK) {
    return 0;
  }
  return primary;
}

bool WifiManagerHasIp(void) { return g_has_ip; }

esp_netif_t *WifiManagerGetNetif(void) { return g_sta_netif; }

void WifiManagerGetMac(uint8_t out[6]) { memcpy(out, g_sta_mac, 6); }

const char *WifiManagerGetIpStr(void) { return g_sta_ip; }
