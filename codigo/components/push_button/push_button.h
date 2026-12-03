/*
 * push_button.h - driver de botões por interrupção (ESP32-C6, ESP-IDF).
 *
 * Ligação: GPIO --[botão]-- GND, com pull-up interno (Lab 3, Fig. 1b).
 *   Pino a 1: botão solto; pino a 0: botão premido (lógica ativa a zero).
 *
 * Utilização:
 *   1. Criar uma estrutura push_button_t global ou static por botão.
 *   2. Chamar push_button_init() para cada botão.
 *   3. Chamar push_button_start() uma única vez, depois de registar todos.
 *   4. Numa tarefa, esperar por eventos com push_button_wait_event() ou
 *      apenas por pressões com push_button_wait_press().
 *
 * O driver confirma tanto a pressão como a libertação. Uma nova pressão
 * só é possível depois de uma libertação confirmada. Todos os botões são
 * tratados de forma independente, mesmo quando são usados em simultâneo.
 */

#pragma once

#include <stdint.h>             // uint32_t
#include <stdbool.h>            // bool, true, false
#include "esp_err.h"            // esp_err_t, ESP_OK, ESP_ERR_*
#include "driver/gpio.h"        // gpio_num_t
#include "freertos/FreeRTOS.h"  // TickType_t, portMAX_DELAY

/*
 * Tempo mínimo sem flancos observados antes de aceitar uma mudança de estado.
 * Aplica-se igualmente ao premir e ao largar. Cada novo flanco reinicia
 * a contagem deste botão; não é um tempo de bloqueio entre duas pressões.
 * Aumentar se os contactos apresentarem bouncing superior a 20 ms.
 */
#define PUSH_BUTTON_DEBOUNCE_MS 20

/*
 * Identificação de um botão. O estado interno do debounce fica no driver.
 * Não alterar estes campos depois de push_button_init().
 * A estrutura tem de existir durante toda a utilização do driver.
 */
typedef struct {
    gpio_num_t pin;             // GPIO ligado ao botão
    int id;                     // identificador único escolhido pela aplicação
} push_button_t;

/*
 * Evento produzido apenas quando o estado confirmado muda.
 * pressed = true: pressão; pressed = false: libertação.
 */
typedef struct {
    int id;
    bool pressed;
} push_button_event_t;

/**
 * @brief Regista um botão e configura o GPIO como entrada com pull-up.
 *
 * As interrupções só são ativadas por push_button_start().
 * Não chamar depois de arrancar o driver. Os pinos, ids e estruturas
 * devem ser distintos.
 *
 * @param btn Estrutura persistente a preencher.
 * @param pin GPIO do botão.
 * @param id Identificador devolvido nos eventos.
 * @return ESP_OK ou um código de erro.
 */
esp_err_t push_button_init(push_button_t *btn, gpio_num_t pin, int id);

/**
 * @brief Arranca a tarefa de debounce e ativa as interrupções dos botões.
 *
 * Chamar uma vez, depois de registar todos os botões e antes de esperar
 * por eventos. Um botão mantido premido no arranque não gera uma pressão
 * artificial; primeiro tem de ser libertado.
 * Com PM ativo, impede light sleep automático até existir suporte de wake-up
 * por botão validado. Não chamar light sleep manual durante a utilização.
 *
 * @return ESP_OK ou um código de erro.
 */
esp_err_t push_button_start(void);

/**
 * @brief Espera por uma pressão ou libertação confirmada de qualquer botão.
 *
 * A tarefa fica bloqueada na fila, sem espera ativa. A fila é partilhada
 * por ambas as funções de espera e destina-se a uma única tarefa consumidora.
 *
 * @param event Onde guardar o evento.
 * @param timeout Tempo máximo de espera em ticks (portMAX_DELAY: infinito).
 * @return true se recebeu um evento, false se não recebeu ou o argumento é inválido.
 */
bool push_button_wait_event(push_button_event_t *event, TickType_t timeout);

/**
 * @brief Espera apenas por uma pressão confirmada de qualquer botão.
 *
 * Consome e ignora eventos de libertação. O timeout é global, ou seja,
 * não é reiniciado cada vez que se ignora uma libertação.
 *
 * @param id Onde guardar o identificador do botão premido.
 * @param timeout Tempo máximo de espera em ticks.
 * @return true se recebeu uma pressão, false se não recebeu.
 */
bool push_button_wait_press(int *id, TickType_t timeout);

/**
 * @brief Lê diretamente o nível lógico atual do GPIO, sem debounce.
 *
 * Útil para verificar a ligação elétrica no arranque. Para reagir a
 * ações do utilizador, usar os eventos confirmados.
 *
 * @param btn Botão previamente registado.
 * @return true se o pino está a zero, false se está a um ou btn é NULL.
 */
bool push_button_is_pressed(const push_button_t *btn);

/**
 * @brief Total de eventos confirmados descartados por falta de espaço na fila.
 *
 * O contador é cumulativo, saturado e seguro entre tarefas. Uma perda
 * significa que não é possível reconstruir todas as ações do utilizador.
 * Consultar periodicamente, mesmo que não cheguem eventos novos.
 */
uint32_t push_button_get_dropped_events(void);

/**
 * @brief Estado confirmado do botão, independente dos eventos em fila.
 *
 * @return true se premido; false se solto, não registado ou driver parado.
 * Permite recuperar estados após uma perda, mas não ações de toggle perdidas.
 */
bool push_button_get_stable_state(const push_button_t *btn);
