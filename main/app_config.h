// Compile-time configuration for the real-time WiFi link-health analyzer.
//
// Single source of tuning: pins, periods, priorities, network endpoints and the
// uplink selection. Object-like macros are ALL_CAPS (Google C++ Style).

#ifndef MAIN_APP_CONFIG_H_
#define MAIN_APP_CONFIG_H_

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Network credentials/endpoints live in secrets.h (git-ignored). Copy
// secrets.h.example to secrets.h and fill it in — this keeps secrets out of
// version control.
#include "secrets.h"

// ---------------------------------------------------------------------------
// Uplink selection (how MQTT telemetry leaves the board)
// ---------------------------------------------------------------------------
// APP_UPLINK_WIFI     : WiFi STA carries MQTT; sniffing (when enabled) runs in
//                       promiscuous mode on the AP's channel (single channel).
//                       -> Reaches modes "Simulador" and "WiFi promiscuo".
// APP_UPLINK_ETHERNET : W5500 (wired) carries MQTT; the WiFi radio is dedicated
//                       to sniffing (NULL mode, fixed channel). No STA.
//                       -> Reaches mode "WiFi promiscuo + W5500".
#define APP_UPLINK_WIFI 0
#define APP_UPLINK_ETHERNET 1

#ifndef APP_UPLINK
#define APP_UPLINK APP_UPLINK_WIFI
#endif

// ---------------------------------------------------------------------------
// WiFi (STA credentials are only used when APP_UPLINK == APP_UPLINK_WIFI)
// ---------------------------------------------------------------------------
// WIFI_SSID and WIFI_PASSWORD are provided by secrets.h (git-ignored).
#define WIFI_MAX_RETRY 8

// Channel used for capture when the radio is dedicated to sniffing
// (APP_UPLINK_ETHERNET). With APP_UPLINK_WIFI the channel follows the AP.
#define SNIFFER_FIXED_CHANNEL 1

// ---------------------------------------------------------------------------
// GPIO assignments
// ---------------------------------------------------------------------------
#define BUTTON_GPIO GPIO_NUM_0      // BOOT button: aperiodic event source.
#define LED_RED_GPIO GPIO_NUM_25    // Lit in SNIFFER mode.
#define LED_GREEN_GPIO GPIO_NUM_26  // Lit in SIMULATOR mode.
#define LED_BLUE_GPIO GPIO_NUM_27   // Blinks when the FCS error rate is high.

// W5500 over SPI (only used when APP_UPLINK == APP_UPLINK_ETHERNET).
#define ETH_SPI_HOST SPI3_HOST
#define ETH_SPI_SCLK_GPIO GPIO_NUM_18
#define ETH_SPI_MOSI_GPIO GPIO_NUM_23
#define ETH_SPI_MISO_GPIO GPIO_NUM_19
#define ETH_SPI_CS_GPIO GPIO_NUM_5
#define ETH_SPI_INT_GPIO GPIO_NUM_4
#define ETH_SPI_CLOCK_MHZ 12

// ---------------------------------------------------------------------------
// MQTT
// ---------------------------------------------------------------------------
// MQTT_BROKER_URI, MQTT_USERNAME and MQTT_PASSWORD come from secrets.h.
// The browser dashboard uses the WebSocket endpoint (port 8884, path /mqtt).
#define MQTT_TOPIC "/rt_monitor"
#define MQTT_DEVICE_ID "esp32_rt_01"

// ---------------------------------------------------------------------------
// Task periods (ms). Implicit deadlines equal to the periods.
// ---------------------------------------------------------------------------
#define PERIOD_ACQUISITION_MS 50
#define PERIOD_ANALYSIS_MS 50
#define PERIOD_MQTT_MS 200
#define PERIOD_DISPLAY_MS 500

// Aperiodic (polling) server that handles the button.
#define APERIODIC_SERVER_PERIOD_MS 20
#define APERIODIC_SERVER_BUDGET_MS 5

// ---------------------------------------------------------------------------
// Task priorities (Deadline Monotonic; FreeRTOS: higher number = higher prio).
// Shortest deadline -> highest priority.
// ---------------------------------------------------------------------------
#define PRIORITY_APERIODIC_SERVER (configMAX_PRIORITIES - 1)
#define PRIORITY_ACQUISITION (tskIDLE_PRIORITY + 4)
#define PRIORITY_ANALYSIS (tskIDLE_PRIORITY + 3)
#define PRIORITY_MQTT (tskIDLE_PRIORITY + 2)
#define PRIORITY_DISPLAY (tskIDLE_PRIORITY + 1)

// ---------------------------------------------------------------------------
// Task stack sizes (bytes).
// ---------------------------------------------------------------------------
#define STACK_APERIODIC_SERVER 2560
#define STACK_ACQUISITION 4096
#define STACK_ANALYSIS 4096
#define STACK_MQTT 6144
#define STACK_DISPLAY 3072

// ---------------------------------------------------------------------------
// Buffering and limits
// ---------------------------------------------------------------------------
// Frame metadata queue: producer is the promiscuous callback (or the simulator),
// consumer is the analysis task.
#define FRAME_QUEUE_LENGTH 64

// Upper bound of frames drained per analysis cycle. Bounds the analysis WCET so
// an RF burst cannot make the task overrun its deadline; surplus frames wait in
// the queue (or are dropped, counted in dropped_records).
#define MAX_FRAMES_PER_ANALYSIS_CYCLE 32

// Bounded table of distinct transmitter MACs (for the unique-device count).
// Bounded on purpose: a high-cardinality structure would break determinism.
#define DEVICE_TABLE_SIZE 32

// Software debounce window for the button ISR.
#define BUTTON_DEBOUNCE_MS 200

// FCS error rate (%) above which the blue LED blinks.
#define FCS_ERROR_BLINK_THRESHOLD_PERCENT 5.0

// Simulator: synthetic frames generated per acquisition period.
#define SIM_FRAMES_PER_CYCLE 4

// ---------------------------------------------------------------------------
// Depuracao / instrumentacao do RTOS (didatico)
// ---------------------------------------------------------------------------
// Em 1 habilita: (a) trace por tarefa a cada ativacao via ESP_LOGD -- visivel
// com o log em nivel DEBUG (idf.py monitor + log level DEBUG); (b) relatorio
// periodico de uso de CPU e folga de pilha por tarefa via ESP_LOGI. Usa as
// run-time stats do FreeRTOS (ja habilitadas em sdkconfig.defaults).
#define RT_TRACE_ENABLED 1
// Periodo do relatorio de RTOS, em ciclos da DisplayTask (cada ciclo = 500 ms).
#define RT_TRACE_REPORT_EVERY 8

// ---------------------------------------------------------------------------
// Injecao de quadros defeituosos (didatico) -- ver main/fault_injector.c
// ---------------------------------------------------------------------------
// Em 1, injeta quadros sinteticos com erro de FCS (e IP exposto) no pipeline,
// para o dashboard mostrar a taxa de erro subindo e o LED azul piscar sob
// demanda (ex.: na apresentacao, sem depender de interferencia fisica). E
// SINTETICO -- mantenha em 0 para captura/medicao reais.
#define FAULT_INJECTION_ENABLED 0
// Quadros defeituosos injetados por ciclo de aquisicao (50 ms) quando ligado.
#define FAULT_INJECTION_FRAMES_PER_CYCLE 2

#endif  // MAIN_APP_CONFIG_H_
