/**
 * @file rt_tasks.c
 * @brief Conjunto de tarefas de tempo real, servidor aperiodico do botao e I/O.
 *
 * ===================== MAPA DESTE ARQUIVO (onde esta o que) =================
 *  IMPORTANTE: o "escalonador" e o PROPRIO FreeRTOS (preemptivo, prioridade
 *  fixa). Nao ha um escalonador escrito a mao. O que configuramos aqui e':
 *    - PRIORIDADES (Deadline Monotonic): em app_config.h (PRIORITY_*). Menor
 *      deadline -> maior numero -> maior prioridade.
 *    - CRIACAO das tarefas: funcao RtTasksStart(), no FIM deste arquivo: e onde
 *      os 5 xTaskCreate ligam cada funcao a sua prioridade. E o ponto de partida
 *      para entender o sistema.
 *
 *  Secoes, em ordem:
 *    1. Estado compartilhado (g_mode, g_button_pressed).
 *    2. Instrumentacao/relatorio do RTOS (RT_TRACE_ENABLED).
 *    3. LEDs e nomes de modo.
 *    4. Botao: ISR (so sinaliza) + HandleButtonPress (troca de modo).
 *    5. AperiodicServerTask (servidor de polling do botao).
 *    6. Tarefas periodicas: Acquisition, Analysis, Mqtt, Display.
 *    7. Setup: ConfigureGpios e RtTasksStart (cria as tarefas).
 *
 *  Passo a passo conceito -> codigo: docs/Guia do Codigo RTOS.md.
 * ===========================================================================
 */
#include "rt_tasks.h"

#include <string.h>

#include "app_config.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "ethernet_link.h"
#include "fault_injector.h"
#include "frame_queue.h"
#include "frame_simulator.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_publisher.h"
#include "network_stats.h"
#include "wifi_manager.h"

static const char *kTag = "rt_tasks";

// Shared operating mode. Single aligned enum: written only by the aperiodic
// server, read by several tasks; `volatile` is sufficient.
static volatile SystemMode g_mode = kModeSimulator;

// Set by the (debounced) button ISR, consumed by the aperiodic server.
static volatile bool g_button_pressed = false;

SystemMode RtTasksGetMode(void) { return g_mode; }

// --------------------------------------------------------------------------
// (2) Instrumentacao / relatorio de tempo real (didatico; RT_TRACE_ENABLED).
//
// Cada tarefa chama RT_TICK(...) por ciclo, incrementando um contador. A
// DisplayTask, a cada RT_TRACE_REPORT_EVERY ciclos, chama RtTasksReport(), que
// imprime (em ESP_LOGI -- visivel no monitor SEM configurar nivel de log) por
// tarefa: prioridade, ativacoes na janela (-> periodo efetivo), uso de CPU e
// folga de pilha. E a forma de "ver" o escalonamento DM em operacao.
// Para habilitar: defina RT_TRACE_ENABLED 1 em app_config.h, recompile e grave.
// --------------------------------------------------------------------------
#if RT_TRACE_ENABLED
typedef enum {
  kTraceServer = 0,
  kTraceAcq,
  kTraceAnalysis,
  kTraceMqtt,
  kTraceDisplay,
  kTraceTaskCount,
} TraceTask;

// Nomes IGUAIS aos passados a xTaskCreate (para casar com uxTaskGetSystemState).
static const char *const kTraceNames[kTraceTaskCount] = {
    "aperiodic", "acquisition", "analysis", "mqtt", "display"};

static volatile uint32_t g_run_count[kTraceTaskCount];

#define RT_TICK(t) (g_run_count[(t)]++)

/**
 * @brief Relatorio periodico do RTOS: ativacoes/periodo, CPU e pilha por tarefa.
 *
 * Combina contadores proprios (ativacoes na janela -> periodo efetivo, prova o
 * escalonamento periodico) com as run-time stats do FreeRTOS
 * (@c uxTaskGetSystemState: CPU acumulada e folga de pilha). Buffer estatico
 * para nao alocar no regime permanente. So compila com ::RT_TRACE_ENABLED.
 */
static void RtTasksReport(void) {
  static TaskStatus_t s_tasks[24];
  uint32_t total_run = 0;
  UBaseType_t n = uxTaskGetSystemState(s_tasks, 24, &total_run);
  const uint32_t window_ms = (uint32_t)RT_TRACE_REPORT_EVERY * PERIOD_DISPLAY_MS;

  ESP_LOGI(kTag, "==== RTOS report (janela ~%lu ms; cpu = media desde o boot) ====",
           (unsigned long)window_ms);
  for (int t = 0; t < kTraceTaskCount; t++) {
    uint32_t runs = g_run_count[t];
    g_run_count[t] = 0;
    uint32_t period_ms = runs ? window_ms / runs : 0;

    uint32_t cpu = 0, stack = 0, prio = 0;
    for (UBaseType_t i = 0; i < n; i++) {
      if (strcmp(s_tasks[i].pcTaskName, kTraceNames[t]) == 0) {
        cpu = (total_run > 0)
                  ? (uint32_t)(((uint64_t)s_tasks[i].ulRunTimeCounter * 100ULL) /
                               total_run)
                  : 0;
        stack = (uint32_t)s_tasks[i].usStackHighWaterMark;
        prio = (uint32_t)s_tasks[i].uxCurrentPriority;
        break;
      }
    }
    ESP_LOGI(kTag,
             "  %-12s prio=%lu ativacoes=%lu (~%lu ms) cpu=%lu%% pilha_livre=%lu",
             kTraceNames[t], (unsigned long)prio, (unsigned long)runs,
             (unsigned long)period_ms, (unsigned long)cpu, (unsigned long)stack);
  }
}
#else
#define RT_TICK(t) ((void)0)
#endif

// --------------------------------------------------------------------------
// LEDs
// --------------------------------------------------------------------------
// LED mapping for the three modes (the blue LED stays reserved for the FCS
// alarm, handled by DisplayTask):
//   Simulador          -> verde
//   Sniffer/WiFi       -> vermelho
//   Sniffer/Ethernet   -> vermelho + verde
static void UpdateModeLeds(void) {
  bool sim = (g_mode == kModeSimulator);
  bool eth = (g_mode == kModeSnifferEth);
  gpio_set_level(LED_GREEN_GPIO, sim || eth);
  gpio_set_level(LED_RED_GPIO, !sim);
}

// Human-readable mode name (also used as the JSON "mode" elsewhere).
static const char *ModeName(SystemMode m) {
  switch (m) {
    case kModeSimulator: return "SIMULADOR";
    case kModeSnifferWifi: return "SNIFFER_WIFI";
    case kModeSnifferEth: return "SNIFFER_ETH";
    default: return "?";
  }
}

// Compact mode label for the periodic display log.
static const char *ModeShort(SystemMode m) {
  switch (m) {
    case kModeSimulator: return "SIM";
    case kModeSnifferWifi: return "SNF-W";
    case kModeSnifferEth: return "SNF-E";
    default: return "?";
  }
}

// --------------------------------------------------------------------------
// Button / aperiodic event handling
// --------------------------------------------------------------------------
/**
 * @brief ISR do botao (borda de descida) com debounce por software.
 *
 * Apenas sinaliza o evento (seta uma flag); todo o trabalho roda depois no
 * servidor aperiodico, limitado pelo orcamento. Mantida minima por ser ISR.
 */
static void IRAM_ATTR ButtonIsrHandler(void *arg) {
  (void)arg;
  static volatile int64_t last_us = 0;
  int64_t now = esp_timer_get_time();
  if (now - last_us >= BUTTON_DEBOUNCE_MS * 1000) {
    last_us = now;
    g_button_pressed = true;  // Defer all real work to the polling server.
  }
}

// Runs in the aperiodic server context. Advances to the next mode in the cycle
// (Simulador -> Sniffer/WiFi -> Sniffer/Ethernet -> ...). Seleciona a fonte de
// captura por modo: no Sniffer/WiFi liga a captura promiscua do radio; no
// Sniffer/Ethernet liga a analise dos quadros do W5500. O uplink MQTT e sempre
// o WiFi (o W5500 e dedicado a analisar o enlace cabeado). Mantida curta para
// caber no orcamento do servidor; o bring-up pesado do W5500 ocorreu no boot.
static void HandleButtonPress(void) {
  g_mode = (SystemMode)((g_mode + 1) % kSystemModeCount);
  WifiManagerSetSnifferEnabled(g_mode == kModeSnifferWifi);
  EthernetLinkSetCaptureEnabled(g_mode == kModeSnifferEth);
  NetworkStatsReset();
  UpdateModeLeds();
  ESP_LOGI(kTag, "Modo: %s", ModeName(g_mode));
}

/**
 * @brief Servidor aperiodico (polling server) do botao.
 *
 * Tarefa periodica de alta prioridade que, uma vez por periodo, recarrega um
 * orcamento fixo e atende qualquer evento de botao pendente. A latencia de
 * resposta de pior caso e um periodo do servidor mais o tempo do tratador; o
 * orcamento limita a carga aperiodica para que as tarefas periodicas mantenham
 * seus deadlines.
 *
 * @param pv Nao usado.
 */
static void AperiodicServerTask(void *pv) {
  (void)pv;
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(APERIODIC_SERVER_PERIOD_MS);

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    RT_TICK(kTraceServer);

    int32_t budget_us = APERIODIC_SERVER_BUDGET_MS * 1000;
    while (g_button_pressed && budget_us > 0) {
      g_button_pressed = false;
      int64_t start_us = esp_timer_get_time();
      HandleButtonPress();
      budget_us -= (int32_t)(esp_timer_get_time() - start_us);
    }
  }
}

// --------------------------------------------------------------------------
// Periodic tasks
// --------------------------------------------------------------------------
/**
 * @brief Tarefa de aquisicao (50 ms).
 *
 * No modo Simulador esta tarefa e o produtor de quadros; nos modos sniffer o
 * callback do radio produz e esta tarefa apenas fica ociosa dentro do periodo.
 *
 * @param pv Nao usado.
 */
static void AcquisitionTask(void *pv) {
  (void)pv;
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(PERIOD_ACQUISITION_MS);
  FrameRecord record;

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    RT_TICK(kTraceAcq);
    if (g_mode == kModeSimulator) {
      for (int i = 0; i < SIM_FRAMES_PER_CYCLE; i++) {
        FrameSimulatorGenerate(&record);
        FrameQueuePush(&record);
      }
    }
    // Injecao de quadros defeituosos (no-op se FAULT_INJECTION_ENABLED == 0);
    // ativa em todos os modos para um gatilho de erros de FCS sob demanda.
    FaultInjectorInject();
  }
}

/**
 * @brief Tarefa de analise (50 ms): drena a fila e atualiza as estatisticas.
 *
 * Dreno limitado a ::MAX_FRAMES_PER_ANALYSIS_CYCLE quadros por periodo, de modo
 * que uma rajada de captura nao estique a tarefa alem do seu deadline. Mede o
 * WCET observado apos o vTaskDelayUntil (so o tempo de trabalho).
 *
 * @param pv Nao usado.
 */
static void AnalysisTask(void *pv) {
  (void)pv;
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(PERIOD_ANALYSIS_MS);
  FrameRecord record;
  uint64_t wcet_us = 0;
  uint32_t cycle = 0;

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    RT_TICK(kTraceAnalysis);

    // Measure execution time *after* the delay so WCET reflects work only.
    int64_t start_us = esp_timer_get_time();

    // Bounded drain: at most MAX_FRAMES_PER_ANALYSIS_CYCLE per period, so a
    // capture burst cannot stretch this task past its deadline.
    int processed = 0;
    while (processed < MAX_FRAMES_PER_ANALYSIS_CYCLE && FrameQueuePop(&record)) {
      NetworkStatsRecordFrame(&record);
      processed++;
    }

    uint64_t elapsed_us = (uint64_t)(esp_timer_get_time() - start_us);
    if (elapsed_us > wcet_us) {
      wcet_us = elapsed_us;
    }
    if (++cycle >= 1000) {
      ESP_LOGI(kTag, "WCET observado da analise: %llu us",
               (unsigned long long)wcet_us);
      cycle = 0;
    }
  }
}

/**
 * @brief Tarefa de MQTT (200 ms): publica o snapshot das estatisticas em JSON.
 * @param pv Nao usado.
 */
static void MqttTask(void *pv) {
  (void)pv;
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(PERIOD_MQTT_MS);
  LinkStats snapshot;

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    RT_TICK(kTraceMqtt);
    NetworkStatsGetSnapshot(&snapshot);
    MqttPublisherPublishStats(g_mode, &snapshot);
  }
}

/**
 * @brief Tarefa de display (500 ms): LED azul (alarme de FCS) e log de estado.
 *
 * Pisca o LED azul quando a taxa de erro de FCS excede
 * ::FCS_ERROR_BLINK_THRESHOLD_PERCENT e emite uma linha de log com os
 * principais indicadores.
 *
 * @param pv Nao usado.
 */
static void DisplayTask(void *pv) {
  (void)pv;
  TickType_t last_wake = xTaskGetTickCount();
  const TickType_t period = pdMS_TO_TICKS(PERIOD_DISPLAY_MS);
  LinkStats snapshot;
  bool blue_on = false;
#if RT_TRACE_ENABLED
  uint32_t report_cycle = 0;
#endif

  for (;;) {
    vTaskDelayUntil(&last_wake, period);
    RT_TICK(kTraceDisplay);
    NetworkStatsGetSnapshot(&snapshot);

    double fcs_rate =
        (snapshot.total_frames > 0)
            ? (100.0 * snapshot.fcs_errors / snapshot.total_frames)
            : 0.0;

    if (fcs_rate > FCS_ERROR_BLINK_THRESHOLD_PERCENT) {
      blue_on = !blue_on;
      gpio_set_level(LED_BLUE_GPIO, blue_on);
    } else {
      blue_on = false;
      gpio_set_level(LED_BLUE_GPIO, 0);
    }

    ESP_LOGI(kTag,
             "modo=%s quadros=%u fps=%.0f rssi_med=%.0f fcs=%.1f%% ch=%u",
             ModeShort(g_mode), (unsigned)snapshot.total_frames,
             snapshot.frames_per_sec, snapshot.rssi_avg, fcs_rate,
             (unsigned)snapshot.current_channel);
#if RT_TRACE_ENABLED
    if (++report_cycle >= RT_TRACE_REPORT_EVERY) {
      report_cycle = 0;
      RtTasksReport();
    }
#endif
  }
}

// --------------------------------------------------------------------------
// Setup
// --------------------------------------------------------------------------
/** @brief Configura os GPIOs dos LEDs (saida) e do botao (entrada + ISR). */
static void ConfigureGpios(void) {
  gpio_config_t led_cfg = {
      .pin_bit_mask = (1ULL << LED_RED_GPIO) | (1ULL << LED_GREEN_GPIO) |
                      (1ULL << LED_BLUE_GPIO),
      .mode = GPIO_MODE_OUTPUT,
      .intr_type = GPIO_INTR_DISABLE,
  };
  gpio_config(&led_cfg);

  gpio_config_t btn_cfg = {
      .pin_bit_mask = (1ULL << BUTTON_GPIO),
      .mode = GPIO_MODE_INPUT,
      .pull_up_en = GPIO_PULLUP_ENABLE,
      .intr_type = GPIO_INTR_NEGEDGE,
  };
  gpio_config(&btn_cfg);

  // O servico de ISR de GPIO ja foi instalado em app_main (antes do W5500);
  // aqui so registramos o tratador do botao.
  gpio_isr_handler_add(BUTTON_GPIO, ButtonIsrHandler, NULL);
}

bool RtTasksStart(void) {
  ConfigureGpios();
  UpdateModeLeds();  // Boots in SIMULATOR mode (sniffer disabled).

  xTaskCreate(AperiodicServerTask, "aperiodic", STACK_APERIODIC_SERVER, NULL,
              PRIORITY_APERIODIC_SERVER, NULL);
  xTaskCreate(AcquisitionTask, "acquisition", STACK_ACQUISITION, NULL,
              PRIORITY_ACQUISITION, NULL);
  xTaskCreate(AnalysisTask, "analysis", STACK_ANALYSIS, NULL, PRIORITY_ANALYSIS,
              NULL);
  xTaskCreate(MqttTask, "mqtt", STACK_MQTT, NULL, PRIORITY_MQTT, NULL);
  xTaskCreate(DisplayTask, "display", STACK_DISPLAY, NULL, PRIORITY_DISPLAY,
              NULL);
  return true;
}
