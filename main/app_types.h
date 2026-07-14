/**
 * @file app_types.h
 * @brief Tipos de dados compartilhados do analisador de saude de enlace WiFi.
 *
 * Escopo: ferramenta autorizada de analise de enlace da rede do proprio
 * autor/laboratorio. Registra metadados de PHY (RSSI, SNR, piso de ruido,
 * canal, tamanho), a classe do quadro 802.11, o MAC do transmissor e, para
 * quadros de dados, os IPv4 de origem/destino (best-effort). Nao decodifica nem
 * armazena o conteudo do payload alem do necessario para ler o cabecalho IP.
 */
#ifndef MAIN_APP_TYPES_H_
#define MAIN_APP_TYPES_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Modo de operacao, percorrido em runtime pelo botao.
 *
 * O ciclo do botao e Simulador -> Sniffer/WiFi -> Sniffer/Ethernet ->
 * Simulador. O modo seleciona a fonte de dados e, nos modos sniffer, qual
 * uplink carrega a telemetria MQTT.
 */
typedef enum {
  kModeSimulator = 0,    /**< Quadros sinteticos; sem captura; MQTT via WiFi. */
  kModeSnifferWifi = 1,  /**< Captura 802.11 real; MQTT via WiFi. */
  kModeSnifferEth = 2,   /**< Captura 802.11 real; MQTT via W5500 (cabeado),
                              com fallback para WiFi se o W5500 estiver ausente. */
} SystemMode;

/** @brief Quantidade de modos de operacao (para o ciclo modular do botao). */
#define kSystemModeCount 3

/**
 * @brief Classe do quadro 802.11.
 *
 * A ordem espelha @c wifi_promiscuous_pkt_type_t do esp-idf, de modo que o
 * callback promiscuo possa fazer cast direto do tipo recebido.
 */
typedef enum {
  kFrameMgmt = 0,  /**< Gerencia (beacon, probe, association, ...). */
  kFrameCtrl = 1,  /**< Controle (ACK, RTS/CTS, ...). */
  kFrameData = 2,  /**< Dados (pode carregar IP). */
  kFrameMisc = 3,  /**< Nao classificado. */
} FrameClass;

/**
 * @brief Metadados de um unico quadro capturado ou gerado.
 *
 * Unidade transportada pela @ref FrameQueuePush "fila" do produtor (callback
 * promiscuo ou simulador) ate a tarefa de analise.
 */
typedef struct {
  uint64_t timestamp_us;  /**< Instante da captura (esp_timer, microssegundos). */
  int8_t rssi;            /**< Forca do sinal recebido (dBm). */
  int8_t noise_floor;     /**< Piso de ruido (dBm). */
  int8_t snr;             /**< Relacao sinal/ruido (dB) = rssi - noise_floor. */
  uint8_t channel;        /**< Canal 2.4 GHz (1-13). */
  uint16_t length;        /**< Tamanho do quadro em bytes (sig_len). */
  uint8_t frame_class;    /**< Valor de @ref FrameClass. */
  bool fcs_error;         /**< Verdadeiro se o quadro falhou o checksum (FCS). */
  uint8_t tx_mac[6];      /**< Endereco do transmissor (802.11 address 2). */
  bool has_ip;            /**< Verdadeiro se um IPv4 origem/destino foi extraido. */
  uint32_t src_ip;        /**< IPv4 de origem (ordem de host). */
  uint32_t dst_ip;        /**< IPv4 de destino (ordem de host). */
} FrameRecord;

/** @brief Numero maximo de dispositivos detalhados na lista por-dispositivo. */
#define DEVICE_LIST_SIZE 5

/**
 * @brief Dados por dispositivo (uma entrada da lista de ate DEVICE_LIST_SIZE).
 *
 * Complementa os totais agregados com um detalhamento dos primeiros
 * dispositivos distintos vistos (contagem, ultimo RSSI e ultimo par de IPs).
 */
typedef struct {
  uint8_t mac[6];    /**< MAC do transmissor. */
  uint32_t frames;   /**< Quadros vistos deste dispositivo. */
  int8_t last_rssi;  /**< RSSI do ultimo quadro deste dispositivo (dBm). */
  bool has_ip;       /**< Verdadeiro se ja houve um IP associado. */
  uint32_t src_ip;   /**< Ultimo IPv4 de origem (ordem de host). */
  uint32_t dst_ip;   /**< Ultimo IPv4 de destino (ordem de host). */
} DeviceInfo;

/**
 * @brief Estatisticas agregadas de saude do enlace.
 *
 * Acessar somente pelo modulo network_stats (protegido por mutex). Os
 * contadores sao cumulativos desde o ultimo reset (que ocorre a cada troca de
 * modo); as medias sao incrementais e as taxas sao calculadas em janela.
 */
typedef struct {
  uint32_t total_frames;     /**< Total de quadros analisados. */
  uint32_t mgmt_frames;      /**< Quadros de gerencia. */
  uint32_t ctrl_frames;      /**< Quadros de controle. */
  uint32_t data_frames;      /**< Quadros de dados. */
  uint32_t fcs_errors;       /**< Quadros com erro de FCS. */
  uint32_t dropped_records;  /**< Quadros perdidos por fila cheia (sobrecarga). */
  int32_t rssi_min;          /**< RSSI minimo (dBm). */
  int32_t rssi_max;          /**< RSSI maximo (dBm). */
  double rssi_avg;           /**< RSSI medio (dBm). */
  int32_t snr_min;           /**< SNR minimo (dB). */
  int32_t snr_max;           /**< SNR maximo (dB). */
  double snr_avg;            /**< SNR medio (dB). */
  double noise_floor_avg;    /**< Piso de ruido medio (dBm). */
  double avg_frame_len;      /**< Tamanho medio do quadro (bytes). */
  double frames_per_sec;     /**< Taxa de quadros (janela movel de ~1 s). */
  uint8_t current_channel;   /**< Canal do ultimo quadro. */
  uint32_t unique_devices;   /**< MACs transmissores distintos (tabela limitada). */
  uint8_t last_tx_mac[6];    /**< MAC do transmissor mais recente. */
  bool has_last_ip;          /**< Verdadeiro se ja houve um IP extraido. */
  uint32_t last_src_ip;      /**< IPv4 origem mais recente (ordem de host). */
  uint32_t last_dst_ip;      /**< IPv4 destino mais recente (ordem de host). */
  DeviceInfo device_list[DEVICE_LIST_SIZE];  /**< Detalhe dos primeiros N devices. */
  uint32_t device_list_count;                /**< Entradas validas em device_list. */
} LinkStats;

#endif  // MAIN_APP_TYPES_H_
