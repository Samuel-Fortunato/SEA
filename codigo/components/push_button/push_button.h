/*
 * push_button.h - interface do driver de UM push button por interrupção (ESP32-C6, ESP-IDF).
 *
 * Ligação do botão: GPIO --[botão]-- GND. Usa o pull-up interno do ESP32-C6
 * (Lab 3, Fig. 1b, sem montar a resistência a tracejado), por isso:
 *   botão solto   -> o pino lê 1 (3,3 V através do pull-up)
 *   botão premido -> o pino lê 0 (ligado ao GND)   => lógica invertida
 *
 * Como se usa:
 *   1. Criar uma variável push_button_t por botão (global ou static).
 *   2. Chamar push_button_init() uma vez para cada botão.
 *   3. Numa tarefa, chamar push_button_wait_press() em ciclo: devolve o id do
 *      botão que foi premido.
 *
 * Como funciona por dentro (Lab 3, secção 3.3):
 *   flanco 1->0 no pino -> ISR (interrupção) -> fila do FreeRTOS -> push_button_wait_press()
 *   A ISR só põe o botão na fila; o debounce é feito em push_button_wait_press(), fora da ISR.
 */

#pragma once                // garante que este ficheiro só é incluído uma vez por ficheiro .c

#include <stdbool.h>        // tipo bool (true / false)
#include <stdint.h>         // tipo int64_t (inteiro de 64 bits, usado para o tempo em microssegundos)
#include "esp_err.h"        // tipo esp_err_t e códigos ESP_OK / ESP_ERR_*
#include "driver/gpio.h"    // tipo gpio_num_t e funções do GPIO
#include "freertos/FreeRTOS.h"  // tipo TickType_t (tempo em ticks do FreeRTOS)

/*
 * PUSH_BUTTON_LOCKOUT_MS
 * Tempo de bloqueio na ISR, em milissegundos. Um flanco que chegue a menos de 50 ms
 * do flanco anterior do MESMO botão é considerado bouncing e ignorado.
 * Aumentar se uma só pressão for contada duas vezes.
 */
#define PUSH_BUTTON_LOCKOUT_MS  50

/*
 * PUSH_BUTTON_CONFIRM_MS
 * Tempo de confirmação, em milissegundos. Depois de receber um flanco da fila,
 * espera-se este tempo e volta-se a ler o pino: só se ainda estiver a 0 é que
 * conta como pressão. Serve para ignorar os flancos falsos que aparecem ao LARGAR o botão.
 */
#define PUSH_BUTTON_CONFIRM_MS  20

/*
 * push_button_t
 * Estrutura com tudo o que o driver precisa de saber sobre UM botão.
 * Cada botão tem a sua variável deste tipo; o driver guarda um ponteiro para ela
 * e a ISR usa-a, por isso a variável tem de existir enquanto o programa corre
 * (declarar como global ou static, nunca como variável local temporária).
 */
typedef struct {
    gpio_num_t pin;            // número do GPIO onde o botão está ligado (ex.: GPIO_NUM_10)
    int id;                    // número escolhido por quem usa o driver para identificar o botão;
                               // é este valor que push_button_wait_press() devolve
    volatile int64_t last_us;  // instante (em microssegundos desde o arranque) do último flanco
                               // visto pela ISR; usado para o bloqueio de PUSH_BUTTON_LOCKOUT_MS.
                               // volatile: avisa o compilador de que é alterado dentro da ISR,
                               // para não guardar o valor em cache num registo
} push_button_t;

/*
 * push_button_init
 * O que faz: prepara um botão. Configura o pino como entrada, com pull-up interno e
 *   interrupção no flanco descendente (1 -> 0 = premir), e liga o pino à ISR do driver.
 *   Na primeira vez que é chamada cria também a fila partilhada e instala o serviço
 *   de interrupções do GPIO.
 * Parâmetros:
 *   btn - ponteiro para a estrutura do botão (preenchida por esta função)
 *   pin - GPIO onde o botão está ligado
 *   id  - número que identifica este botão (devolvido depois por push_button_wait_press)
 * Devolve: ESP_OK se correu bem, ou o código de erro (ex.: ESP_ERR_INVALID_ARG se btn
 *   for NULL, ESP_ERR_NO_MEM se não houver memória para a fila, ou o erro do driver GPIO).
 */
esp_err_t push_button_init(push_button_t *btn, gpio_num_t pin, int id);

/*
 * push_button_wait_press
 * O que faz: bloqueia a tarefa que a chama (sem gastar CPU) até algum botão ser premido,
 *   já com debounce feito. Os flancos falsos são descartados aqui dentro.
 * Parâmetros:
 *   id      - ponteiro onde é escrito o id do botão premido (o id dado em push_button_init)
 *   timeout - tempo máximo de espera em ticks; portMAX_DELAY = esperar para sempre
 * Devolve: true se houve uma pressão válida (e *id foi preenchido);
 *   false se passou o timeout sem pressões ou se push_button_init() nunca foi chamado.
 */
bool push_button_wait_press(int *id, TickType_t timeout);

/*
 * push_button_is_pressed
 * O que faz: lê o pino neste instante, sem debounce.
 * Parâmetros:
 *   btn - botão a ler
 * Devolve: true se o botão está premido (pino a 0), false se está solto (pino a 1).
 */
bool push_button_is_pressed(const push_button_t *btn);
