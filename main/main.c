/**
 * @file main.c
 * @brief Ponto de entrada: analisador de saude de enlace WiFi (ESP32).
 *
 * Demonstra escalonamento Deadline Monotonic, tarefas periodicas com
 * vTaskDelayUntil, um servidor aperiodico (polling) para o botao, WCET
 * limitado, estado compartilhado protegido por mutex e telemetria MQTT/JSON.
 *
 * Modo de operacao (runtime, pelo botao), ciclo de 3 estados:
 *   - Simulador        -> quadros sinteticos.
 *   - Sniffer/WiFi     -> captura 802.11 promiscua (enlace sem fio).
 *   - Sniffer/Ethernet -> captura os quadros do W5500 (enlace cabeado).
 * Em todos os modos o uplink MQTT e o WiFi; o W5500 e apenas o sniffer cabeado.
 *
 * app_main apenas conecta os modulos na ordem necessaria. O WiFi STA e o W5500
 * (best-effort) sao inicializados no boot, fora do caminho de tempo real.
 */

#include "app_config.h"
#include "driver/gpio.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "frame_queue.h"
#include "mqtt_publisher.h"
#include "network_stats.h"
#include "nvs_flash.h"
#include "rt_tasks.h"
#include "wifi_manager.h"

#include "ethernet_link.h"

static const char *kTag = "app";

/** @brief Inicializa o NVS, apagando-o e recriando se a versao/paginas mudaram. */
static void InitNvs(void) {
  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES ||
      err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_ERROR_CHECK(nvs_flash_erase());
    err = nvs_flash_init();
  }
  ESP_ERROR_CHECK(err);
}

/**
 * @brief Funcao principal: inicializa NVS, rede, estado, MQTT e as tarefas RT.
 */
void app_main(void) {
  ESP_LOGI(kTag, "Iniciando analisador de saude de enlace (ESP32)");

  InitNvs();
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());

  if (!NetworkStatsInit() || !FrameQueueInit()) {
    ESP_LOGE(kTag, "Falha ao inicializar estado compartilhado");
    return;
  }

  // O servico de ISR de GPIO precisa existir antes do W5500 (que registra um ISR
  // no pino INT durante a init) e do botao. Instalado uma vez aqui; a chamada
  // redundante em RtTasksStart retorna ESP_ERR_INVALID_STATE e e ignorada.
  gpio_install_isr_service(0);

  // WiFi STA: primary uplink and channel reference for the sniffer. Always
  // connected (the Simulador and Sniffer/WiFi modes publish through it).
  WifiManagerInit(/*connect_sta=*/true);

  // W5500: sniffer da rede cabeada usado pelo modo Sniffer/Ethernet. Best-effort
  // -- se o modulo estiver ausente o boot continua e aquele modo apenas nao
  // captura. O bring-up ocorre aqui (fora do caminho RT) para manter o tratador
  // do botao dentro do orcamento.
  if (!EthernetLinkInit()) {
    ESP_LOGW(kTag, "W5500 indisponivel; modo Sniffer/Ethernet ficara sem captura");
  }

  // O uplink MQTT e sempre o WiFi (o W5500 e dedicado a captura cabeada).
  if (WifiManagerGetNetif() != NULL) {
    esp_netif_set_default_netif(WifiManagerGetNetif());
  }

  MqttPublisherInit();

  if (!RtTasksStart()) {
    ESP_LOGE(kTag, "Falha ao criar tarefas de tempo real");
    return;
  }

  ESP_LOGI(kTag, "Sistema inicializado - modo SIMULADOR");
}
