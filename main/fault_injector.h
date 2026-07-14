/**
 * @file fault_injector.h
 * @brief Injecao de quadros "defeituosos" sinteticos para demonstracao.
 *
 * Ferramenta DIDATICA, desligada por padrao. Quando habilitada por
 * ::FAULT_INJECTION_ENABLED (app_config.h), injeta no mesmo pipeline de analise
 * quadros com erro de FCS (e um par de IPs exposto), para que o dashboard mostre
 * a taxa de erro subindo e o LED azul piscar "sob demanda" -- util na banca sem
 * depender de interferencia fisica (micro-ondas, sinal fraco). E sintetico (nao
 * e captura real); por isso fica fora do caminho normal, atras de um #define.
 */
#ifndef MAIN_FAULT_INJECTOR_H_
#define MAIN_FAULT_INJECTOR_H_

/**
 * @brief Injeta ::FAULT_INJECTION_FRAMES_PER_CYCLE quadros defeituosos na fila.
 *
 * No-op (nao faz nada) quando ::FAULT_INJECTION_ENABLED for 0. Pensado para ser
 * chamado uma vez por ciclo de aquisicao (50 ms).
 */
void FaultInjectorInject(void);

#endif  // MAIN_FAULT_INJECTOR_H_
