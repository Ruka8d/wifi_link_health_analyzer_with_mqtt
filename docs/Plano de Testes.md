# Plano de Testes e Roteiro de Demonstração

**Projeto:** Analisador de Saúde de Enlace WiFi em Tempo Real (ESP32 / FreeRTOS)
**Disciplina:** Sistemas em Tempo Real — UERGS

Este plano tem duas partes: **A — Sistema e dashboard** (o que o sistema mostra e
como interpretar) e **B — Núcleo de tempo real** (como o RTOS funciona, para você
entender e explicar na banca). Cada teste traz *objetivo*, *passos*, *resultado
esperado* e *o que prova + onde está no código*.

## Preparação

1. Em [main/app_config.h](../main/app_config.h): `WIFI_SSID`/`WIFI_PASSWORD` e as
   credenciais MQTT preenchidas.
2. Gravar: `flash_esp32.bat` (ou `idf.py -p COM5 flash monitor`). Segurar **BOOT**
   no "Connecting…", soltar no "Writing…".
3. Abrir [dashboard/index.html](../dashboard/index.html) no navegador (status deve
   virar "MQTT: Conectado ✅" após ~10–13 s, quando o WiFi pega IP e o TLS conecta).
4. Para os testes de RTOS (Parte B), gravar com `RT_TRACE_ENABLED 1` em
   [main/app_config.h](../main/app_config.h) e, no monitor, usar nível de log
   **DEBUG** para ver o trace por tarefa (`idf.py monitor`, depois `Ctrl+T` `Ctrl+Y`
   ou ajustar `CONFIG_LOG_DEFAULT_LEVEL`).

---

## Parte A — Sistema e dashboard

### A1. Pipeline completo (modo Simulador)
- **Objetivo:** ver o fluxo produtor → fila → análise → estatísticas → MQTT →
  dashboard funcionando ponta a ponta, sem rádio.
- **Passos:** após o boot (modo inicial = Simulador, LED verde), observar o
  dashboard.
- **Esperado:** badge **SIMULADOR**; `quadros/s` ≈ 80; gráficos de taxa e RSSI
  avançando; `descartados` = 0.
- **Prova / código:** o `AcquisitionTask` produz ([rt_tasks.c](../main/rt_tasks.c)),
  o `AnalysisTask` consome, o `MqttTask` publica. A geração é
  [frame_simulator.c](../main/frame_simulator.c).

### A2. Captura WiFi real (modo Sniffer/WiFi)
- **Objetivo:** capturar quadros 802.11 reais e interpretar as métricas.
- **Passos:** apertar **BOOT** 1×. LED vermelho.
- **Esperado:** badge **SNIFFER_WIFI**; `mgmt_frames` domina (beacons);
  `ctrl_frames` ≈ 0 (o promíscuo do ESP32 não entrega controle); RSSI real;
  `last_src_ip`/`last_dst_ip` = "-" em rede WPA2 (payload cifrado);
  `unique_devices` sobe.
- **Prova / código:** callback promíscuo `PromiscuousRxCb` e `ParseAddresses` em
  [wifi_manager.c](../main/wifi_manager.c). Interpretação detalhada na
  *Documentação Técnica*, seção "Interpretação dos dados".

### A3. Lista de até 5 dispositivos
- **Objetivo:** detalhar dispositivos individuais além dos totais.
- **Passos:** no modo sniffer, observar a tabela "Dispositivos".
- **Esperado:** até 5 linhas com MAC, contagem de quadros, RSSI e (se houver) IPs.
- **Prova / código:** `UpdateDeviceList` em [network_stats.c](../main/network_stats.c)
  (tabela de tamanho fixo — bounded, determinística).

### A4. Captura cabeada (modo Sniffer/Ethernet) — requer W5500
- **Objetivo:** analisar o enlace cabeado pelo W5500.
- **Pré-requisito:** módulo W5500 ligado (SPI 18/23/19/5/4) e cabo no TP-Link.
- **Passos:** apertar **BOOT** 2× (LED vermelho+verde).
- **Esperado:** badge **SNIFFER_ETH**; em rede comutada chegam sobretudo
  broadcast/ARP/DHCP + tráfego próprio (limitação do switch — ver observação);
  sem RSSI/SNR (não há rádio no cabo). O uplink MQTT continua pelo WiFi.
- **Prova / código:** `EthCaptureInput` em [ethernet_link.c](../main/ethernet_link.c)
  (intercepta o caminho L2 do W5500 via `esp_eth_update_input_path`).
- **Observação:** o Archer C50 é um switch sem *port mirroring*; para ver todo o
  tráfego cabeado seria preciso um hub ou switch gerenciado. A limitação é, ela
  mesma, um ponto a explicar: **meio compartilhado (WiFi) × comutado (cabo)**.

### A5. Comparativo WiFi × cabeado
- **Objetivo:** comparar os dois enlaces lado a lado.
- **Passos:** alternar entre Sniffer/WiFi e Sniffer/Ethernet; observar o painel
  "Comparativo".
- **Esperado:** duas colunas preenchidas; o cabo mostra ~0 erros de FCS e "N/A"
  em RSSI; o WiFi mostra erros/retransmissões — exatamente a diferença esperada.
- **Prova / código:** o dashboard separa por `mode` (`renderComparison` em
  [dashboard/index.html](../dashboard/index.html)).

### A6. Exercitar o dashboard sem hardware
- **Objetivo:** forçar cenários difíceis de reproduzir no ar (erros, IP exposto).
- **Passos:** `pip install paho-mqtt`; rodar
  `python tools/dashboard_test_publisher.py` (ciclo) ou `--scenario errors` / `ip`.
- **Esperado:** `erros` eleva FCS acima do limiar (card e LED azul piscando no
  firmware real); `ip` preenche `last_src_ip/dst_ip` e a coluna de IP da lista.
- **Prova / código:** [tools/dashboard_test_publisher.py](../tools/dashboard_test_publisher.py).

---

## Parte B — Núcleo de tempo real (RTOS)

> Para esta parte, gravar com `RT_TRACE_ENABLED 1` (ver Preparação).

### B1. Escalonamento Deadline Monotonic e ativações periódicas
- **Objetivo:** ver o padrão periódico e a ordem de prioridades.
- **Passos:** com o trace ligado e log em DEBUG, observar no monitor as linhas
  `[<us>] aperiodic/acquisition/analysis/mqtt/display`.
- **Esperado:** o servidor aperiódico ativa a cada ~20 ms; aquisição/análise a
  cada ~50 ms; MQTT ~200 ms; display ~500 ms — e o de menor deadline tem
  prioridade maior.
- **Prova / código:** `RT_TRACE(...)` em cada tarefa e as prioridades em
  [main/app_config.h](../main/app_config.h) (`PRIORITY_*`); uso de
  `vTaskDelayUntil` em [rt_tasks.c](../main/rt_tasks.c) (período sem *drift*).

### B2. Utilização por tarefa (CPU e pilha)
- **Objetivo:** medir a utilização e relacionar com a análise de escalonabilidade.
- **Passos:** observar o relatório periódico `==== RTOS: N tarefas … ====` (a cada
  ~4 s) com CPU% e pilha mínima livre por tarefa.
- **Esperado:** soma de CPU das tarefas da aplicação bem abaixo do limite de
  Liu & Layland ($U_{lub}(5)\approx0{,}743$); pilhas com folga (não próximas de 0).
- **Prova / código:** `RtTasksReport` (usa `uxTaskGetSystemState`) em
  [rt_tasks.c](../main/rt_tasks.c); run-time stats habilitadas em
  [sdkconfig.defaults](../sdkconfig.defaults).

### B3. Servidor aperiódico sob rajada (botão)
- **Objetivo:** mostrar que um evento aperiódico não ameaça os deadlines.
- **Passos:** apertar o **BOOT** várias vezes em sequência (rajada) e observar as
  métricas periódicas.
- **Esperado:** `quadros/s` e a cadência das tarefas permanecem estáveis; o
  trabalho do botão é limitado pelo **orçamento** (5 ms a cada 20 ms).
- **Prova / código:** `AperiodicServerTask` e `HandleButtonPress` em
  [rt_tasks.c](../main/rt_tasks.c) (orçamento `APERIODIC_SERVER_BUDGET_MS`); a ISR
  `ButtonIsrHandler` só sinaliza (com *debounce*).

### B4. Medição empírica de WCET
- **Objetivo:** obter o $C_i$ da análise sem ferramentas estáticas.
- **Passos:** observar no log `rt_tasks: WCET observado da analise: <X> us`.
- **Esperado:** valor estável e pequeno (centenas de µs), bem abaixo do período de
  50 ms — pois o trabalho por ciclo é **limitado**.
- **Prova / código:** medição com `esp_timer_get_time` após o `vTaskDelayUntil` e
  `MAX_FRAMES_PER_ANALYSIS_CYCLE` em [rt_tasks.c](../main/rt_tasks.c).

### B5. Sobrecarga da fila e descarte contabilizado
- **Objetivo:** mostrar a defesa de tempo real contra rajadas do produtor.
- **Passos:** provocar sobrecarga — p.ex. reduzir temporariamente
  `MAX_FRAMES_PER_ANALYSIS_CYCLE` (ou capturar num canal muito cheio) — e observar
  `descartados` (`dropped_records`).
- **Esperado:** sob rajada, `dropped_records` cresce em vez de o sistema perder
  deadline ou crescer memória sem limite.
- **Prova / código:** `FrameQueuePush` não-bloqueante com contador em
  [frame_queue.c](../main/frame_queue.c); dreno limitado no `AnalysisTask`.

### B6. Determinismo de memória
- **Objetivo:** justificar a previsibilidade temporal pela ausência de alocação no
  regime permanente.
- **Passos:** explicar (e, opcionalmente, logar `esp_get_free_heap_size()` no
  início e após minutos de operação) que o *heap* livre fica estável.
- **Esperado:** sem `malloc`/`free` no laço permanente; *heap* livre estável
  (sem fragmentação progressiva). Estruturas são limitadas (fila, tabelas).
- **Prova / código:** alocação só na inicialização (`xTaskCreate`,
  `xQueueCreate`, `xSemaphoreCreateMutex`); tabelas de tamanho fixo em
  [network_stats.c](../main/network_stats.c). Ver a seção de memória na
  *Documentação Técnica*.

---

## Checklist rápido para a banca

| # | Demonstra | Como |
|---|-----------|------|
| A1 | Pipeline RT completo | boot + dashboard |
| A2 | Captura 802.11 + interpretação | BOOT 1× |
| A3 | Estrutura por dispositivo (bounded) | tabela de devices |
| A4/A5 | Sem fio × cabeado | BOOT 2× + comparativo |
| B1 | DM + ativação periódica | trace por tarefa |
| B2 | Utilização / escalonabilidade | relatório de CPU/pilha |
| B3 | Servidor aperiódico | rajada no BOOT |
| B4 | WCET empírico | log de WCET |
| B5 | Fila limitada (defesa RT) | dropped_records |
| B6 | Memória determinística | heap estável |
