#ifndef HOSTTEST_ESP_TIMER_H_
#define HOSTTEST_ESP_TIMER_H_
#include <stdint.h>
// Defined by the test (test_network_stats.c) so it can control time.
int64_t esp_timer_get_time(void);
#endif  // HOSTTEST_ESP_TIMER_H_
