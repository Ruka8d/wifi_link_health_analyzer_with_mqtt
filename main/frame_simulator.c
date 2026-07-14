/**
 * @file frame_simulator.c
 * @brief Implementacao do gerador de quadros sinteticos (modo SIMULADOR).
 */
#include "frame_simulator.h"

#include <string.h>

#include "app_config.h"
#include "esp_random.h"
#include "esp_timer.h"

/**
 * @brief Mapeia um byte aleatorio 0..255 numa classe de quadro.
 *
 * Mistura realista: maioria de dados, alguma gerencia, poucos de controle.
 *
 * @param r Byte aleatorio.
 * @return Classe de quadro escolhida.
 */
static FrameClass PickFrameClass(uint8_t r) {
  if (r < 150) {
    return kFrameData;
  } else if (r < 230) {
    return kFrameMgmt;
  }
  return kFrameCtrl;
}

void FrameSimulatorGenerate(FrameRecord *record) {
  uint32_t r = esp_random();

  record->timestamp_us = (uint64_t)esp_timer_get_time();
  record->rssi = (int8_t)(-90 + (int)(r % 61));            // -90..-30 dBm.
  record->noise_floor = (int8_t)(-96 + (int)((r >> 4) % 6));  // -96..-91 dBm.
  record->snr = (int8_t)(record->rssi - record->noise_floor);
  record->channel = SNIFFER_FIXED_CHANNEL;
  record->length = (uint16_t)(64 + ((r >> 8) % 1473));     // 64..1536 bytes.
  record->frame_class = (uint8_t)PickFrameClass((uint8_t)((r >> 24) & 0xFF));
  record->fcs_error = (((r >> 16) & 0xFF) < 8);            // ~3% FCS errors.

  // Simulate a small population of devices so the unique-device count and the
  // last-MAC field are meaningful.
  uint8_t device = (uint8_t)(r % 6);
  uint8_t mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, device};
  memcpy(record->tx_mac, mac, 6);

  // Data frames occasionally carry an IPv4 pair (192.168.0.x -> gateway).
  if (record->frame_class == kFrameData && ((r >> 20) & 1)) {
    record->has_ip = true;
    record->src_ip = (192u << 24) | (168u << 16) | (0u << 8) | (10u + device);
    record->dst_ip = (192u << 24) | (168u << 16) | (0u << 8) | 1u;
  } else {
    record->has_ip = false;
    record->src_ip = 0;
    record->dst_ip = 0;
  }
}
