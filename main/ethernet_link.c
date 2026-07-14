/**
 * @file ethernet_link.c
 * @brief Implementacao do bring-up do W5500 (SPI) e tratadores de evento.
 */
#include "ethernet_link.h"

#include <stdlib.h>
#include <string.h>

#include "app_config.h"
#include "app_types.h"
#include "driver/spi_master.h"
#include "esp_eth.h"
#include "esp_eth_mac.h"
#include "esp_eth_phy.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "frame_queue.h"

static const char *kTag = "eth_link";

static esp_netif_t *g_eth_netif = NULL;
static esp_eth_handle_t g_eth_handle = NULL;
static volatile bool g_connected = false;
static volatile bool g_has_ip = false;
static uint8_t g_eth_mac[6] = {0};  // MAC atribuido ao W5500 (identidade).
// Captura cabeada: quando ligada (modo Sniffer/Ethernet), os quadros recebidos
// pelo W5500 sao analisados em vez de entregues a pilha TCP/IP.
static volatile bool g_capture_enabled = false;

/**
 * @brief Caminho de entrada L2 do W5500: analisa cada quadro Ethernet recebido.
 *
 * Substitui a entrega a pilha TCP/IP (esp_eth_update_input_path). Quando a
 * captura esta ligada, extrai o MAC de origem e, para IPv4, os IPs origem/
 * destino, monta um FrameRecord (sem campos de PHID de radio -- RSSI/SNR/canal
 * nao se aplicam ao cabo) e o enfileira. Em rede comutada so chegam broadcast/
 * multicast e o trafego proprio. O buffer pertence ao callback e e liberado aqui.
 *
 * @param eth Handle do driver Ethernet (nao usado).
 * @param buffer Quadro Ethernet (dst[0..5] src[6..11] ethertype[12..13] ...).
 * @param len Tamanho do quadro em bytes.
 * @param priv Nao usado.
 * @return ESP_OK.
 */
static esp_err_t EthCaptureInput(esp_eth_handle_t eth, uint8_t *buffer,
                                 uint32_t len, void *priv) {
  (void)eth;
  (void)priv;
  if (g_capture_enabled && len >= 14) {
    FrameRecord rec;
    memset(&rec, 0, sizeof(rec));
    rec.timestamp_us = (uint64_t)esp_timer_get_time();
    rec.length = (uint16_t)len;
    rec.frame_class = (uint8_t)kFrameData;  // Ethernet: tratado como "dados".
    rec.fcs_error = false;  // O W5500 ja descarta quadros com CRC invalido.
    memcpy(rec.tx_mac, buffer + 6, 6);      // Endereco de origem (src MAC).

    uint16_t ethertype = (uint16_t)((buffer[12] << 8) | buffer[13]);
    if (ethertype == 0x0800 && len >= 14u + 20u) {  // IPv4.
      const uint8_t *ip = buffer + 14;
      if ((ip[0] >> 4) == 4) {
        rec.src_ip = ((uint32_t)ip[12] << 24) | ((uint32_t)ip[13] << 16) |
                     ((uint32_t)ip[14] << 8) | ip[15];
        rec.dst_ip = ((uint32_t)ip[16] << 24) | ((uint32_t)ip[17] << 16) |
                     ((uint32_t)ip[18] << 8) | ip[19];
        rec.has_ip = true;
      }
    }
    FrameQueuePush(&rec);
  }
  free(buffer);
  return ESP_OK;
}

/** @brief Tratador de ETH_EVENT: atualiza o estado de link (connected). */
static void EthEventHandler(void *arg, esp_event_base_t event_base,
                            int32_t event_id, void *event_data) {
  (void)arg;
  (void)event_base;
  (void)event_data;
  switch (event_id) {
    case ETHERNET_EVENT_CONNECTED:
      g_connected = true;
      ESP_LOGI(kTag, "Ethernet conectada");
      break;
    case ETHERNET_EVENT_DISCONNECTED:
      g_connected = false;
      g_has_ip = false;
      ESP_LOGI(kTag, "Ethernet desconectada");
      break;
    case ETHERNET_EVENT_START:
      ESP_LOGI(kTag, "Ethernet iniciada");
      break;
    case ETHERNET_EVENT_STOP:
      ESP_LOGI(kTag, "Ethernet parada");
      break;
    default:
      break;
  }
}

/** @brief Tratador de IP_EVENT_ETH_GOT_IP: marca que o W5500 obteve IP. */
static void GotIpEventHandler(void *arg, esp_event_base_t event_base,
                              int32_t event_id, void *event_data) {
  (void)arg;
  (void)event_base;
  (void)event_id;
  const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)event_data;
  const esp_netif_ip_info_t *ip = &event->ip_info;
  g_has_ip = true;
  ESP_LOGI(kTag, "IP: " IPSTR ", GW: " IPSTR, IP2STR(&ip->ip), IP2STR(&ip->gw));
}

bool EthernetLinkInit(void) {
  // Network interface for Ethernet.
  esp_netif_config_t netif_cfg = ESP_NETIF_DEFAULT_ETH();
  g_eth_netif = esp_netif_new(&netif_cfg);
  if (g_eth_netif == NULL) {
    ESP_LOGE(kTag, "Falha ao criar netif Ethernet");
    return false;
  }

  ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID,
                                             &EthEventHandler, NULL));
  ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP,
                                             &GotIpEventHandler, NULL));

  // SPI bus shared with the W5500.
  spi_bus_config_t bus_cfg = {
      .miso_io_num = ETH_SPI_MISO_GPIO,
      .mosi_io_num = ETH_SPI_MOSI_GPIO,
      .sclk_io_num = ETH_SPI_SCLK_GPIO,
      .quadwp_io_num = -1,
      .quadhd_io_num = -1,
  };
  // Non-fatal from here on: a missing W5500 must not abort the boot, since the
  // module is optional (only the Sniffer+Ethernet mode uses it).
  esp_err_t err = spi_bus_initialize(ETH_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
  if (err != ESP_OK) {
    ESP_LOGW(kTag, "spi_bus_initialize falhou (%s)", esp_err_to_name(err));
    return false;
  }

  spi_device_interface_config_t spi_devcfg = {
      .mode = 0,
      .clock_speed_hz = ETH_SPI_CLOCK_MHZ * 1000 * 1000,
      .queue_size = 20,
      .spics_io_num = ETH_SPI_CS_GPIO,
  };

  eth_w5500_config_t w5500_cfg = ETH_W5500_DEFAULT_CONFIG(ETH_SPI_HOST, &spi_devcfg);
  w5500_cfg.int_gpio_num = ETH_SPI_INT_GPIO;

  eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
  esp_eth_mac_t *mac = esp_eth_mac_new_w5500(&w5500_cfg, &mac_cfg);
  if (mac == NULL) {
    ESP_LOGE(kTag, "Falha ao criar MAC do W5500");
    return false;
  }

  eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
  phy_cfg.reset_gpio_num = -1;  // No dedicated reset line on this wiring.
  esp_eth_phy_t *phy = esp_eth_phy_new_w5500(&phy_cfg);
  if (phy == NULL) {
    ESP_LOGE(kTag, "Falha ao criar PHY do W5500");
    mac->del(mac);
    return false;
  }

  esp_eth_config_t eth_cfg = ETH_DEFAULT_CONFIG(mac, phy);
  if (esp_eth_driver_install(&eth_cfg, &g_eth_handle) != ESP_OK) {
    ESP_LOGW(kTag, "esp_eth_driver_install falhou (W5500 ausente?)");
    return false;
  }

  // Define um MAC real para o W5500 (derivado da base do ESP) e o registra. O
  // W5500 e um sniffer da rede cabeada: nao pede DHCP, entao nao tem IP proprio.
  uint8_t mac_addr[6];
  esp_read_mac(mac_addr, ESP_MAC_ETH);
  esp_eth_ioctl(g_eth_handle, ETH_CMD_S_MAC_ADDR, mac_addr);
  memcpy(g_eth_mac, mac_addr, 6);
  ESP_LOGI(kTag,
           "W5500 MAC: %02x:%02x:%02x:%02x:%02x:%02x (sniffer cabeado, sem IP)",
           mac_addr[0], mac_addr[1], mac_addr[2], mac_addr[3], mac_addr[4],
           mac_addr[5]);

  if (esp_netif_attach(g_eth_netif, esp_eth_new_netif_glue(g_eth_handle)) !=
      ESP_OK) {
    ESP_LOGW(kTag, "esp_netif_attach falhou");
    return false;
  }

  // Intercepta os quadros recebidos para analise (sniffer cabeado) em vez de
  // entrega-los a pilha TCP/IP -- o W5500 nao precisa de IP neste projeto.
  esp_eth_update_input_path(g_eth_handle, EthCaptureInput, NULL);

  if (esp_eth_start(g_eth_handle) != ESP_OK) {
    ESP_LOGW(kTag, "esp_eth_start falhou (W5500 ausente?)");
    return false;
  }

  ESP_LOGI(kTag, "Ethernet (W5500) inicializada");
  return true;
}

bool EthernetLinkIsConnected(void) { return g_connected; }

bool EthernetLinkHasIp(void) { return g_has_ip; }

esp_netif_t *EthernetLinkGetNetif(void) { return g_eth_netif; }

void EthernetLinkSetCaptureEnabled(bool enabled) {
  g_capture_enabled = enabled;
  ESP_LOGI(kTag, "Captura cabeada (W5500) %s", enabled ? "ligada" : "desligada");
}

void EthernetLinkGetMac(uint8_t out[6]) { memcpy(out, g_eth_mac, 6); }
