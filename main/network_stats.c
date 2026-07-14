/**
 * @file network_stats.c
 * @brief Implementacao das estatisticas agregadas (mutex, medias incrementais).
 */
#include "network_stats.h"

#include <string.h>

#include "app_config.h"
#include "esp_timer.h"
#include "frame_queue.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t g_mutex = NULL;
static LinkStats g_stats;

// Sliding 1-second window for the frames-per-second estimate.
static uint64_t g_window_start_us = 0;
static uint32_t g_window_frames = 0;

// Bounded table of distinct transmitter MACs (unique-device count).
static uint8_t g_devices[DEVICE_TABLE_SIZE][6];
static uint32_t g_device_count = 0;

/**
 * @brief Zera estatisticas, janela de fps e tabela de dispositivos.
 * @note Deve ser chamada com o mutex ja tomado.
 */
static void ResetLocked(void) {
  memset(&g_stats, 0, sizeof(g_stats));
  g_stats.rssi_min = 127;
  g_stats.rssi_max = -128;
  g_stats.snr_min = 127;
  g_stats.snr_max = -128;
  g_window_start_us = (uint64_t)esp_timer_get_time();
  g_window_frames = 0;
  memset(g_devices, 0, sizeof(g_devices));
  g_device_count = 0;
}

/** @brief Retorna true se o MAC e todo zeros (transmissor desconhecido). */
static bool MacIsZero(const uint8_t *mac) {
  for (int i = 0; i < 6; i++) {
    if (mac[i] != 0) return false;
  }
  return true;
}

/**
 * @brief Insere um MAC na tabela limitada de dispositivos, se novo e couber.
 * @param mac Endereco do transmissor a registrar.
 */
static void TrackDevice(const uint8_t *mac) {
  if (MacIsZero(mac)) {
    return;
  }
  for (uint32_t i = 0; i < g_device_count; i++) {
    if (memcmp(g_devices[i], mac, 6) == 0) {
      return;  // Already known.
    }
  }
  if (g_device_count < DEVICE_TABLE_SIZE) {
    memcpy(g_devices[g_device_count], mac, 6);
    g_device_count++;
  }
}

/**
 * @brief Atualiza a lista detalhada de ate ::DEVICE_LIST_SIZE dispositivos.
 *
 * Politica: primeiros N MACs distintos vistos desde o reset. Para cada um
 * mantem a contagem de quadros, o ultimo RSSI e o ultimo par de IPs. Tabela de
 * tamanho fixo (limite proposital, pela mesma razao da contagem agregada).
 *
 * @param frame Quadro corrente (ja sob o mutex).
 */
static void UpdateDeviceList(const FrameRecord *frame) {
  if (MacIsZero(frame->tx_mac)) {
    return;
  }
  for (uint32_t i = 0; i < g_stats.device_list_count; i++) {
    if (memcmp(g_stats.device_list[i].mac, frame->tx_mac, 6) == 0) {
      g_stats.device_list[i].frames++;
      g_stats.device_list[i].last_rssi = frame->rssi;
      if (frame->has_ip) {
        g_stats.device_list[i].has_ip = true;
        g_stats.device_list[i].src_ip = frame->src_ip;
        g_stats.device_list[i].dst_ip = frame->dst_ip;
      }
      return;
    }
  }
  if (g_stats.device_list_count < DEVICE_LIST_SIZE) {
    DeviceInfo *d = &g_stats.device_list[g_stats.device_list_count++];
    memcpy(d->mac, frame->tx_mac, 6);
    d->frames = 1;
    d->last_rssi = frame->rssi;
    d->has_ip = frame->has_ip;
    d->src_ip = frame->src_ip;
    d->dst_ip = frame->dst_ip;
  }
}

bool NetworkStatsInit(void) {
  g_mutex = xSemaphoreCreateMutex();
  if (g_mutex == NULL) {
    return false;
  }
  ResetLocked();
  return true;
}

void NetworkStatsReset(void) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  ResetLocked();
  xSemaphoreGive(g_mutex);
}

void NetworkStatsRecordFrame(const FrameRecord *frame) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);

  g_stats.total_frames++;
  switch ((FrameClass)frame->frame_class) {
    case kFrameMgmt: g_stats.mgmt_frames++; break;
    case kFrameCtrl: g_stats.ctrl_frames++; break;
    case kFrameData: g_stats.data_frames++; break;
    default: break;
  }
  if (frame->fcs_error) {
    g_stats.fcs_errors++;
  }

  if (frame->rssi < g_stats.rssi_min) g_stats.rssi_min = frame->rssi;
  if (frame->rssi > g_stats.rssi_max) g_stats.rssi_max = frame->rssi;
  if (frame->snr < g_stats.snr_min) g_stats.snr_min = frame->snr;
  if (frame->snr > g_stats.snr_max) g_stats.snr_max = frame->snr;

  // Numerically stable incremental means.
  const double n = (double)g_stats.total_frames;
  g_stats.rssi_avg += ((double)frame->rssi - g_stats.rssi_avg) / n;
  g_stats.snr_avg += ((double)frame->snr - g_stats.snr_avg) / n;
  g_stats.noise_floor_avg +=
      ((double)frame->noise_floor - g_stats.noise_floor_avg) / n;
  g_stats.avg_frame_len += ((double)frame->length - g_stats.avg_frame_len) / n;

  g_stats.current_channel = frame->channel;

  // Devices and last-seen addresses.
  TrackDevice(frame->tx_mac);
  UpdateDeviceList(frame);
  g_stats.unique_devices = g_device_count;
  memcpy(g_stats.last_tx_mac, frame->tx_mac, 6);
  if (frame->has_ip) {
    g_stats.last_src_ip = frame->src_ip;
    g_stats.last_dst_ip = frame->dst_ip;
    g_stats.has_last_ip = true;
  }

  // Frames-per-second over a rolling ~1 s window.
  g_window_frames++;
  uint64_t now_us = (uint64_t)esp_timer_get_time();
  uint64_t elapsed_us = now_us - g_window_start_us;
  if (elapsed_us >= 1000000ULL) {
    g_stats.frames_per_sec = (double)g_window_frames * 1000000.0 / elapsed_us;
    g_window_start_us = now_us;
    g_window_frames = 0;
  }

  xSemaphoreGive(g_mutex);
}

void NetworkStatsGetSnapshot(LinkStats *out) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  g_stats.dropped_records = FrameQueueDroppedCount();
  *out = g_stats;
  if (out->total_frames == 0) {
    out->rssi_min = 0;
    out->rssi_max = 0;
    out->snr_min = 0;
    out->snr_max = 0;
  }
  xSemaphoreGive(g_mutex);
}
