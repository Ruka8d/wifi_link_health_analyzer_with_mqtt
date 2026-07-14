// Host unit test for the pure aggregation logic in network_stats.c.
//
// It compiles the REAL module against tiny stub headers (./stubs) that stand in
// for the ESP-IDF / FreeRTOS APIs, so the logic can be tested on a normal PC
// with no ESP32 toolchain. This is the same host-testing technique used in
// production embedded shops: compile the unit, mock the platform around it.
//
// Build & run:  make run   (from this directory)

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "app_types.h"
#include "network_stats.h"

// --- Symbols the module references but that we do not compile here -----------
static int64_t g_fake_time_us = 0;
int64_t esp_timer_get_time(void) { return g_fake_time_us; }
uint32_t FrameQueueDroppedCount(void) { return 0; }

static FrameRecord MakeFrame(uint8_t cls, int8_t rssi, int8_t snr, uint16_t len,
                             bool fcs) {
  FrameRecord f = {0};
  f.frame_class = cls;
  f.rssi = rssi;
  f.snr = snr;
  f.length = len;
  f.fcs_error = fcs;
  f.tx_mac[5] = 0x01;  // non-zero MAC -> counts as one device
  return f;
}

int main(void) {
  assert(NetworkStatsInit());

  // Two data frames: RSSI -50/-70, SNR 30/10, length 100/200, one FCS error.
  FrameRecord a = MakeFrame(kFrameData, -50, 30, 100, false);
  FrameRecord b = MakeFrame(kFrameData, -70, 10, 200, true);
  NetworkStatsRecordFrame(&a);
  NetworkStatsRecordFrame(&b);

  LinkStats s;
  NetworkStatsGetSnapshot(&s);

  assert(s.total_frames == 2);
  assert(s.data_frames == 2);
  assert(s.mgmt_frames == 0);
  assert(s.fcs_errors == 1);
  assert(fabs(s.rssi_avg + 60.0) < 1e-9);       // (-50 + -70) / 2
  assert(fabs(s.snr_avg - 20.0) < 1e-9);        // (30 + 10) / 2
  assert(fabs(s.avg_frame_len - 150.0) < 1e-9); // (100 + 200) / 2
  assert(s.rssi_min == -70 && s.rssi_max == -50);
  assert(s.unique_devices == 1);

  printf("network_stats host test: OK (2 frames aggregated correctly)\n");

  // TODO (guided exercise): add tests for
  //  - class counters with mixed mgmt/ctrl/data frames;
  //  - the frames-per-second window (advance g_fake_time_us past 1e6 us);
  //  - the bounded device table saturating at DEVICE_TABLE_SIZE;
  //  - NetworkStatsReset() zeroing the counters.
  return 0;
}
