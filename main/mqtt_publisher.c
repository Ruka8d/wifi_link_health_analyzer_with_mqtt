/**
 * @file mqtt_publisher.c
 * @brief Implementacao do cliente MQTT (TLS) e serializacao JSON via cJSON.
 */
#include "mqtt_publisher.h"

#include <stdio.h>

#include "app_config.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ethernet_link.h"
#include "mqtt_client.h"
#include "wifi_manager.h"

static const char *kTag = "mqtt_pub";

static esp_mqtt_client_handle_t g_client = NULL;
static volatile bool g_connected = false;

/**
 * @brief Tratador de eventos do esp-mqtt: rastreia o estado de conexao.
 * @param event_id ID do evento MQTT (connected/disconnected/...).
 */
static void MqttEventHandler(void *handler_args, esp_event_base_t base,
                             int32_t event_id, void *event_data) {
  (void)handler_args;
  (void)base;
  (void)event_data;
  switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
      g_connected = true;
      ESP_LOGI(kTag, "MQTT conectado");
      break;
    case MQTT_EVENT_DISCONNECTED:
      g_connected = false;
      ESP_LOGI(kTag, "MQTT desconectado");
      break;
    default:
      break;
  }
}

void MqttPublisherInit(void) {
  esp_mqtt_client_config_t cfg = {
      .broker.address.uri = MQTT_BROKER_URI,
      // Verificacao TLS do servidor pelo bundle de CAs do ESP-IDF (HiveMQ usa
      // certificado emitido por CA publica presente no bundle).
      .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
      // HiveMQ Cloud exige autenticacao usuario/senha.
      .credentials.username = MQTT_USERNAME,
      .credentials.authentication.password = MQTT_PASSWORD,
  };
  g_client = esp_mqtt_client_init(&cfg);
  esp_mqtt_client_register_event(g_client, ESP_EVENT_ANY_ID, MqttEventHandler,
                                 NULL);
  esp_mqtt_client_start(g_client);
}

bool MqttPublisherIsConnected(void) { return g_connected; }

void MqttPublisherReconnect(void) {
  if (g_client == NULL) {
    return;
  }
  // Drop the current TCP/TLS session and open a new one, so the connection
  // follows the default network interface (used when switching WiFi <-> W5500).
  esp_mqtt_client_disconnect(g_client);
  esp_mqtt_client_reconnect(g_client);
}

void MqttPublisherPublishStats(SystemMode mode, const LinkStats *stats) {
  if (g_client == NULL || !g_connected) {
    return;
  }

  double fcs_rate =
      (stats->total_frames > 0)
          ? (100.0 * stats->fcs_errors / stats->total_frames)
          : 0.0;

  const char *mode_name;
  switch (mode) {
    case kModeSimulator: mode_name = "SIMULADOR"; break;
    case kModeSnifferWifi: mode_name = "SNIFFER_WIFI"; break;
    case kModeSnifferEth: mode_name = "SNIFFER_ETH"; break;
    default: mode_name = "?"; break;
  }

  cJSON *root = cJSON_CreateObject();
  cJSON_AddStringToObject(root, "device_id", MQTT_DEVICE_ID);
  cJSON_AddStringToObject(root, "mode", mode_name);
  cJSON_AddNumberToObject(root, "timestamp_s",
                          (double)esp_timer_get_time() / 1000000.0);

  // Identidade do no (sempre presente): MAC/IP do WiFi e MAC/status do W5500.
  cJSON *node = cJSON_AddObjectToObject(root, "node");
  char macstr[18];
  uint8_t wmac[6];
  WifiManagerGetMac(wmac);
  snprintf(macstr, sizeof(macstr), "%02x:%02x:%02x:%02x:%02x:%02x", wmac[0],
           wmac[1], wmac[2], wmac[3], wmac[4], wmac[5]);
  cJSON_AddStringToObject(node, "wifi_mac", macstr);
  cJSON_AddStringToObject(node, "wifi_ip", WifiManagerGetIpStr());
  uint8_t emac[6];
  EthernetLinkGetMac(emac);
  snprintf(macstr, sizeof(macstr), "%02x:%02x:%02x:%02x:%02x:%02x", emac[0],
           emac[1], emac[2], emac[3], emac[4], emac[5]);
  cJSON_AddStringToObject(node, "eth_mac", macstr);
  cJSON_AddBoolToObject(node, "eth_connected", EthernetLinkIsConnected());

  cJSON *m = cJSON_AddObjectToObject(root, "metrics");
  cJSON_AddNumberToObject(m, "total_frames", stats->total_frames);
  cJSON_AddNumberToObject(m, "frames_per_sec", stats->frames_per_sec);
  cJSON_AddNumberToObject(m, "mgmt_frames", stats->mgmt_frames);
  cJSON_AddNumberToObject(m, "ctrl_frames", stats->ctrl_frames);
  cJSON_AddNumberToObject(m, "data_frames", stats->data_frames);
  cJSON_AddNumberToObject(m, "fcs_errors", stats->fcs_errors);
  cJSON_AddNumberToObject(m, "fcs_error_rate_percent", fcs_rate);
  cJSON_AddNumberToObject(m, "dropped_records", stats->dropped_records);
  cJSON_AddNumberToObject(m, "rssi_min", stats->rssi_min);
  cJSON_AddNumberToObject(m, "rssi_avg", stats->rssi_avg);
  cJSON_AddNumberToObject(m, "rssi_max", stats->rssi_max);
  cJSON_AddNumberToObject(m, "snr_min", stats->snr_min);
  cJSON_AddNumberToObject(m, "snr_avg", stats->snr_avg);
  cJSON_AddNumberToObject(m, "snr_max", stats->snr_max);
  cJSON_AddNumberToObject(m, "noise_floor_avg", stats->noise_floor_avg);
  cJSON_AddNumberToObject(m, "avg_frame_len", stats->avg_frame_len);
  cJSON_AddNumberToObject(m, "channel", stats->current_channel);
  cJSON_AddNumberToObject(m, "unique_devices", stats->unique_devices);

  char mac[18];
  snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x",
           stats->last_tx_mac[0], stats->last_tx_mac[1], stats->last_tx_mac[2],
           stats->last_tx_mac[3], stats->last_tx_mac[4], stats->last_tx_mac[5]);
  cJSON_AddStringToObject(m, "last_tx_mac", mac);

  char ip[16];
  if (stats->has_last_ip) {
    snprintf(ip, sizeof(ip), "%u.%u.%u.%u",
             (unsigned)((stats->last_src_ip >> 24) & 0xFF),
             (unsigned)((stats->last_src_ip >> 16) & 0xFF),
             (unsigned)((stats->last_src_ip >> 8) & 0xFF),
             (unsigned)(stats->last_src_ip & 0xFF));
    cJSON_AddStringToObject(m, "last_src_ip", ip);
    snprintf(ip, sizeof(ip), "%u.%u.%u.%u",
             (unsigned)((stats->last_dst_ip >> 24) & 0xFF),
             (unsigned)((stats->last_dst_ip >> 16) & 0xFF),
             (unsigned)((stats->last_dst_ip >> 8) & 0xFF),
             (unsigned)(stats->last_dst_ip & 0xFF));
    cJSON_AddStringToObject(m, "last_dst_ip", ip);
  } else {
    cJSON_AddStringToObject(m, "last_src_ip", "-");
    cJSON_AddStringToObject(m, "last_dst_ip", "-");
  }

  // Lista detalhada de ate DEVICE_LIST_SIZE dispositivos (com dados por device).
  cJSON *devs = cJSON_AddArrayToObject(m, "devices");
  for (uint32_t i = 0; i < stats->device_list_count; i++) {
    const DeviceInfo *d = &stats->device_list[i];
    cJSON *o = cJSON_CreateObject();
    char dmac[18];
    snprintf(dmac, sizeof(dmac), "%02x:%02x:%02x:%02x:%02x:%02x", d->mac[0],
             d->mac[1], d->mac[2], d->mac[3], d->mac[4], d->mac[5]);
    cJSON_AddStringToObject(o, "mac", dmac);
    cJSON_AddNumberToObject(o, "frames", d->frames);
    cJSON_AddNumberToObject(o, "rssi", d->last_rssi);
    if (d->has_ip) {
      char dip[16];
      snprintf(dip, sizeof(dip), "%u.%u.%u.%u",
               (unsigned)((d->src_ip >> 24) & 0xFF),
               (unsigned)((d->src_ip >> 16) & 0xFF),
               (unsigned)((d->src_ip >> 8) & 0xFF),
               (unsigned)(d->src_ip & 0xFF));
      cJSON_AddStringToObject(o, "src_ip", dip);
      snprintf(dip, sizeof(dip), "%u.%u.%u.%u",
               (unsigned)((d->dst_ip >> 24) & 0xFF),
               (unsigned)((d->dst_ip >> 16) & 0xFF),
               (unsigned)((d->dst_ip >> 8) & 0xFF),
               (unsigned)(d->dst_ip & 0xFF));
      cJSON_AddStringToObject(o, "dst_ip", dip);
    } else {
      cJSON_AddStringToObject(o, "src_ip", "-");
      cJSON_AddStringToObject(o, "dst_ip", "-");
    }
    cJSON_AddItemToArray(devs, o);
  }

  char *json = cJSON_PrintUnformatted(root);
  if (json != NULL) {
    int msg_id = esp_mqtt_client_publish(g_client, MQTT_TOPIC, json, 0,
                                         /*qos=*/1, /*retain=*/0);
    if (msg_id < 0) {
      ESP_LOGW(kTag, "Falha ao publicar MQTT");
    }
    cJSON_free(json);
  }
  cJSON_Delete(root);
}
