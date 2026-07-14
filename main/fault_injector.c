/**
 * @file fault_injector.c
 * @brief Implementacao da injecao de quadros defeituosos sinteticos (didatico).
 */
#include "fault_injector.h"

#include <string.h>

#include "app_config.h"
#include "app_types.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "frame_queue.h"

#if FAULT_INJECTION_ENABLED

// Pequena populacao de MACs "suspeitos" para a lista de dispositivos.
static const uint8_t kFaultMacs[3][6] = {
    {0x02, 0xBA, 0xD0, 0x00, 0x00, 0x01},
    {0x02, 0xBA, 0xD0, 0x00, 0x00, 0x02},
    {0x02, 0xBA, 0xD0, 0x00, 0x00, 0x03},
};

void FaultInjectorInject(void) {
  for (int i = 0; i < FAULT_INJECTION_FRAMES_PER_CYCLE; i++) {
    uint32_t r = esp_random();
    FrameRecord rec;
    memset(&rec, 0, sizeof(rec));
    rec.timestamp_us = (uint64_t)esp_timer_get_time();
    rec.rssi = (int8_t)(-80 + (int)(r % 30));        // -80..-51 dBm
    rec.noise_floor = -95;
    rec.snr = (int8_t)(rec.rssi - rec.noise_floor);
    rec.channel = SNIFFER_FIXED_CHANNEL;
    rec.length = (uint16_t)(64 + (r % 600));
    rec.frame_class = (uint8_t)kFrameData;
    rec.fcs_error = true;  // o ponto: quadro com erro de FCS, sob demanda.
    memcpy(rec.tx_mac, kFaultMacs[r % 3], 6);

    // Expoe momentaneamente um par de IPs (demonstra last_src_ip/dst_ip e a lista).
    rec.has_ip = true;
    rec.src_ip = (192u << 24) | (168u << 16) | (1u << 8) | (100u + (r % 50));
    rec.dst_ip = (8u << 24) | (8u << 16) | (8u << 8) | 8u;  // 8.8.8.8

    FrameQueuePush(&rec);
  }
}

#else  // FAULT_INJECTION_ENABLED

void FaultInjectorInject(void) { /* desligado: no-op */ }

#endif  // FAULT_INJECTION_ENABLED
