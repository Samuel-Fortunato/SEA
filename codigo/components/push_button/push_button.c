/*
 * push_button.c - implementação do driver de UM push button por interrupção.
 * Ver push_button.h para a descrição de como se usa.
 *
 * Funcionamento (Lab 3, secção 3.3):
 *   1. Cada botão gera uma interrupção no flanco descendente (quando é premido).
 *   2. A ISR (push_button_isr_handler) é curta: vê se o flanco não é bouncing e,
 *      se não for, põe o ponteiro do botão na fila push_button_queue.
 *   3. A tarefa da aplicação chama push_button_wait_press(), que tira o botão da fila,
 *      confirma que o pino continua a 0 e devolve o id do botão.
 */

#include "push_button.h"        // interface deste driver (push_button_t, protótipos, constantes)
#include <stddef.h>             // NULL
#include "esp_check.h"          // macros ESP_RETURN_ON_ERROR / ESP_RETURN_ON_FALSE
                                // (se a condição falhar: imprime a mensagem e sai da função com erro)
#include "esp_timer.h"          // esp_timer_get_time(): tempo desde o arranque, em microssegundos
#include "freertos/queue.h"     // filas do FreeRTOS (comunicação ISR -> tarefa), como no Lab 3
#include "freertos/task.h"      // vTaskDelay (esperar sem gastar CPU)

/*
 * push_button_queue
 * Fila do FreeRTOS partilhada por todos os botões. Cada elemento é um ponteiro
 * (push_button_t *) para o botão que gerou a interrupção.
 * É static: só é visível dentro deste ficheiro. Começa a NULL e é criada no
 * primeiro push_button_init().
 */
static QueueHandle_t push_button_queue = NULL;

/*
 * push_button_isr_handler
 * O que faz: rotina de serviço à interrupção (ISR). Corre sempre que há um flanco
 *   descendente num pino de um botão. Ignora flancos de bouncing e põe o botão na fila.
 *   IRAM_ATTR: o código fica na RAM interna, para poder correr mesmo enquanto a
 *   flash está ocupada. Numa ISR não se pode usar printf nem esperar (Lab 3, 3.3).
 * Parâmetros:
 *   arg - o ponteiro passado em gpio_isr_handler_add(), ou seja, o push_button_t do botão
 * Devolve: nada.
 */
static void IRAM_ATTR push_button_isr_handler(void *arg)
{
    push_button_t *btn = (push_button_t *)arg;  // botão que gerou esta interrupção
    int64_t now = esp_timer_get_time();         // instante atual em us (função segura numa ISR)
    int64_t prev = btn->last_us;                // instante do flanco anterior deste botão
    btn->last_us = now;                         // guarda SEMPRE o instante: enquanto houver
                                                // bouncing, o bloqueio vai sendo prolongado
    if (now - prev < PUSH_BUTTON_LOCKOUT_MS * 1000)
        return;                                 // flanco muito perto do anterior = bouncing, ignora

    // Primeiro flanco de uma série: põe o ponteiro do botão na fila.
    // wake: o FreeRTOS põe-no a pdTRUE se este envio acordou uma tarefa
    // com prioridade maior do que a que estava a correr.
    BaseType_t wake = pdFALSE;
    xQueueSendFromISR(push_button_queue, &btn, &wake);
    if (wake)
        portYIELD_FROM_ISR();                   // muda já para essa tarefa ao sair da ISR
}

/*
 * push_button_init
 * O que faz: configura o pino de um botão e liga-o à ISR (ver descrição em push_button.h).
 * Passos:
 *   1. Verifica que btn não é NULL.
 *   2. Na primeira chamada: cria a fila e instala o serviço de interrupções do GPIO.
 *   3. Preenche a estrutura do botão.
 *   4. Configura o pino (entrada, pull-up, interrupção no flanco descendente).
 *   5. Regista a ISR para este pino.
 */
esp_err_t push_button_init(push_button_t *btn, gpio_num_t pin, int id)
{
    // 1. Sem estrutura não há onde guardar o estado do botão
    ESP_RETURN_ON_FALSE(btn != NULL, ESP_ERR_INVALID_ARG, "PUSH_BUTTON", "btn is NULL");

    // 2. Só na primeira chamada (a fila ainda não existe)
    if (push_button_queue == NULL) {
        // Fila com espaço para 16 eventos; cada evento é um ponteiro para um botão
        push_button_queue = xQueueCreate(16, sizeof(push_button_t *));
        ESP_RETURN_ON_FALSE(push_button_queue != NULL, ESP_ERR_NO_MEM, "PUSH_BUTTON", "Failed to create queue");
        // Serviço que permite ter uma ISR diferente por pino (0 = sem opções especiais)
        esp_err_t err = gpio_install_isr_service(0);
        // ESP_ERR_INVALID_STATE quer dizer que outro driver já o instalou: não é erro
        ESP_RETURN_ON_FALSE(err == ESP_OK || err == ESP_ERR_INVALID_STATE, err,
                            "PUSH_BUTTON", "Failed to install GPIO interrupt service");
    }

    // 3. Preencher a estrutura ANTES de ligar a interrupção (a ISR pode correr logo a seguir)
    btn->pin = pin;
    btn->id = id;
    btn->last_us = 0;           // nenhum flanco visto ainda

    // 4. Configuração do pino, igual ao Lab 3 (secção 3.3)
    gpio_config_t ioCfg = {
        .pin_bit_mask = 1ULL << pin,             // máscara de bits só com este pino
        .mode = GPIO_MODE_INPUT,                 // pino de entrada
        .pull_up_en = GPIO_PULLUP_ENABLE,        // pull-up interno: solto = 1
        .pull_down_en = GPIO_PULLDOWN_DISABLE,   // sem pull-down
        .intr_type = GPIO_INTR_NEGEDGE           // interrupção no flanco descendente (1 -> 0 = premir)
    };
    ESP_RETURN_ON_ERROR(gpio_config(&ioCfg), "PUSH_BUTTON", "Failed to configure GPIO%d", pin);

    // 5. Ligar este pino à ISR; o argumento passado à ISR é o próprio botão
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(pin, push_button_isr_handler, btn),
                        "PUSH_BUTTON", "Failed to add interrupt handler for GPIO%d", pin);
    return ESP_OK;
}

/*
 * push_button_wait_press
 * O que faz: espera por uma pressão válida em qualquer botão (ver descrição em push_button.h).
 * Passos:
 *   1. Espera na fila (a tarefa fica bloqueada, o CPU fica livre para outras tarefas).
 *   2. Quando chega um botão, espera PUSH_BUTTON_CONFIRM_MS e volta a ler o pino.
 *   3. Se ainda está premido, é uma pressão real: devolve o id.
 *      Se já está solto, era bouncing ao largar: ignora e volta ao passo 1.
 */
bool push_button_wait_press(int *id, TickType_t timeout)
{
    push_button_t  *btn;         // botão recebido da fila
    if (push_button_queue == NULL)
        return false;           // push_button_init() nunca foi chamado

    // 1. xQueueReceive devolve pdTRUE quando recebe um elemento, pdFALSE no timeout
    while (xQueueReceive(push_button_queue, &btn, timeout) == pdTRUE) {
        // 2. Ao largar o botão também há flancos descendentes (bouncing):
        //    só uma pressão real continua a 0 passados PUSH_BUTTON_CONFIRM_MS.
        vTaskDelay(pdMS_TO_TICKS(PUSH_BUTTON_CONFIRM_MS));
        // 3. Confirmar
        if (push_button_is_pressed(btn)) {
            *id = btn->id;
            return true;
        }
    }
    return false;               // passou o timeout sem nenhuma pressão válida
}

/*
 * push_button_is_pressed
 * O que faz: lê o nível do pino agora (ver descrição em push_button.h).
 * Lógica invertida: nível 0 = premido.
 */
bool push_button_is_pressed(const push_button_t *btn)
{
    return gpio_get_level(btn->pin) == 0;
}
