/*
 * task_buttons.c - task dos 5 botões do TX (comando remoto).
 *
 * Responsabilidade (Diogo-tarefas.md, ponto 2):
 *   Esperar por pressões CONFIRMADAS com o driver push_button e enviar o ID do
 *   botão (button_id_t) para ctx->button_queue. Esta task NÃO interpreta o menu,
 *   os Flaps nem o Gear: isso é feito pela task_interface (Samuel), que lê a fila.
 *
 * Funcionamento (igual ao driver push_button, Lab 3 secção 3.3):
 *   flanco 1->0 no pino -> ISR do driver (bloqueio de 50 ms) -> fila interna do driver
 *   -> push_button_wait_press() (confirmação de 20 ms) -> esta task -> button_queue
 *
 * Contrato com o resto do firmware (contratos-firmware.md e tx_runtime.h):
 *   - Prioridade TX_BUTTON_PRIORITY (4), stack TX_BUTTON_STACK_BYTES (2048 B), por evento.
 *   - O argumento da task é um tx_context_t* criado pelo main.c ANTES de criar a task.
 *   - O main.c tem de criar a fila assim:
 *         ctx->button_queue = xQueueCreate(TX_BUTTON_QUEUE_LEN, sizeof(button_id_t));
 *     e inicializar ctx->diagnostics_lock = portMUX_INITIALIZER_UNLOCKED.
 *   - Os botões (GPIO, pull-up, interrupções) são inicializados AQUI, no arranque
 *     da task; o main.c não precisa de chamar push_button_init().
 *   - Envio não bloqueante: se a fila estiver cheia (16 eventos por ler), o evento é
 *     descartado e conta-se em ctx->diagnostics.button_drops (diagnóstico de queue cheia).
 *
 * Ligação física (pinout.md): botão entre o GPIO e o GND, pull-up interno.
 *   GPIO19 Flaps, GPIO20 Down, GPIO21 OK, GPIO22 Up, GPIO23 Gear (definidos em tx_pinout.h).
 */

#include <stdbool.h>        // tipo bool
#include <stddef.h>         // NULL
#include "esp_err.h"        // esp_err_t, ESP_OK, esp_err_to_name()
#include "esp_log.h"        // ESP_LOGI / ESP_LOGW / ESP_LOGE (mensagens no monitor série)
#include "push_button.h"    // driver dos botões por interrupção (push_button_t, init, wait_press)
#include "tx_pinout.h"      // GPIO de cada botão (TX_BTN_FLAPS, TX_BTN_GEAR, ...)
#include "tx_runtime.h"      // tx_context_t, button_id_t, BTN_COUNT, task_buttons()

/*
 * TAG
 * Etiqueta que aparece no início de cada mensagem de log desta task
 * (ex.: "W (1234) TASK_BUTTONS: ..."). static const: só deste ficheiro, só leitura.
 */
static const char *TAG = "TASK_BUTTONS";

/*
 * button_pins
 * GPIO de cada botão, indexado pelo button_id_t (BTN_FLAPS = 0, ..., BTN_OK = 4).
 * Assim o índice do array, o id dado ao driver e o valor enviado para a fila são
 * sempre o mesmo número. Para trocar a ordem dos botões basta mudar tx_pinout.h.
 */
static const gpio_num_t button_pins[BTN_COUNT] = {
    [BTN_FLAPS] = TX_BTN_FLAPS,     // GPIO19
    [BTN_GEAR]  = TX_BTN_GEAR,      // GPIO23
    [BTN_UP]    = TX_BTN_UP,        // GPIO22
    [BTN_DOWN]  = TX_BTN_DOWN,      // GPIO20
    [BTN_OK]    = TX_BTN_OK,        // GPIO21
};

/*
 * button_names
 * Nome de cada botão, só para as mensagens de log (indexado pelo button_id_t).
 */
static const char *const button_names[BTN_COUNT] = {
    [BTN_FLAPS] = "FLAPS",
    [BTN_GEAR]  = "GEAR",
    [BTN_UP]    = "UP",
    [BTN_DOWN]  = "DOWN",
    [BTN_OK]    = "OK",
};

/*
 * buttons
 * Uma estrutura do driver (push_button_t) por botão. Tem de ser static (existe
 * durante todo o programa), porque a ISR do driver guarda um ponteiro para ela.
 */
static push_button_t buttons[BTN_COUNT];

/*
 * buttons_init
 * O que faz: inicializa os BTN_COUNT botões com o driver push_button (pino como
 *   entrada, pull-up interno, interrupção no flanco descendente) e avisa se algum
 *   botão já está premido no arranque (sinal de ligação errada).
 * Parâmetros: nenhum (usa button_pins[] e buttons[]).
 * Devolve: ESP_OK se todos os botões ficaram prontos; senão o erro do primeiro
 *   botão que falhou (os seguintes já não são inicializados).
 * Passos:
 *   1. Para cada botão, chamar push_button_init() com o id = índice (button_id_t).
 *   2. Se falhar, registar o erro e devolvê-lo.
 *   3. Se o pino já ler "premido", escrever um aviso (botão rodado/curto-circuito).
 */
static esp_err_t buttons_init(void)
{
    for (int i = 0; i < BTN_COUNT; i++) {
        // 1. Configurar o botão i; o id passado ao driver é o próprio índice
        esp_err_t err = push_button_init(&buttons[i], button_pins[i], i);
        // 2. Erro: parar logo e devolver o código
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Falha ao iniciar botao %s (GPIO%d): %s",
                     button_names[i], (int)button_pins[i], esp_err_to_name(err));
            return err;
        }
        // 3. Premido logo no arranque = provavelmente mal ligado
        if (push_button_is_pressed(&buttons[i])) {
            ESP_LOGW(TAG, "GPIO%d (%s) le premido no arranque: verificar ligacao",
                     (int)button_pins[i], button_names[i]);
        }
    }
    return ESP_OK;
}

/*
 * count_drop
 * O que faz: soma 1 ao contador de eventos perdidos (ctx->diagnostics.button_drops)
 *   e devolve o novo total. Usa uma secção crítica curta porque a task de
 *   diagnóstico lê a mesma estrutura (contratos: "secções críticas curtas").
 * Parâmetros:
 *   ctx - contexto partilhado do TX (não pode ser NULL)
 * Devolve: o valor de button_drops depois do incremento (para imprimir fora da
 *   secção crítica; nunca se faz printf/log lá dentro).
 */
static uint32_t count_drop(tx_context_t *ctx)
{
    uint32_t total;                                 // cópia local do contador
    taskENTER_CRITICAL(&ctx->diagnostics_lock);     // início da secção crítica
    total = ++ctx->diagnostics.button_drops;        // incrementa e copia
    taskEXIT_CRITICAL(&ctx->diagnostics_lock);      // fim da secção crítica
    return total;
}

/*
 * task_buttons
 * O que faz: task do FreeRTOS que trata dos botões do TX (ver descrição no topo).
 * Parâmetros:
 *   arg - ponteiro para o tx_context_t partilhado (passado em xTaskCreate pelo main.c).
 *         Tem de ter button_queue criada com elementos de sizeof(button_id_t).
 * Devolve: nada. Em funcionamento normal nunca termina; em caso de erro de
 *   configuração (contexto/fila inexistente ou falha nos GPIO) regista o erro e
 *   apaga-se a si própria (o resto do firmware continua, mas sem botões).
 * Passos:
 *   1. Validar o contexto e a fila.
 *   2. Inicializar os 5 botões.
 *   3. Ciclo infinito: esperar por uma pressão confirmada (bloqueado, sem gastar CPU).
 *   4. Validar o id devolvido pelo driver.
 *   5. Enviar o id para button_queue SEM bloquear; se a fila estiver cheia,
 *      contar o drop e avisar.
 */
void task_buttons(void *arg)
{
    tx_context_t *ctx = (tx_context_t *)arg;    // contexto partilhado do TX

    // 1. Sem contexto ou sem fila não há para onde enviar os eventos
    if (ctx == NULL || ctx->button_queue == NULL) {
        ESP_LOGE(TAG, "Contexto ou button_queue nao inicializados; task terminada");
        vTaskDelete(NULL);                      // NULL = apagar a própria task
        return;                                 // nunca chega aqui; só por clareza
    }

    // 2. Configurar os GPIO e as interrupções dos botões
    if (buttons_init() != ESP_OK) {
        ESP_LOGE(TAG, "Botoes nao inicializados; task terminada");
        vTaskDelete(NULL);
        return;
    }
    taskENTER_CRITICAL(&ctx->diagnostics_lock);
    ctx->diagnostics.buttons_online = true;
    taskEXIT_CRITICAL(&ctx->diagnostics_lock);
    ESP_LOGI(TAG, "Botoes prontos (FLAPS=%d GEAR=%d UP=%d DOWN=%d OK=%d)",
             (int)TX_BTN_FLAPS, (int)TX_BTN_GEAR, (int)TX_BTN_UP,
             (int)TX_BTN_DOWN, (int)TX_BTN_OK);

    // 3. Ciclo principal da task
    for (;;) {
        int id;                                 // id do botão premido (escrito pelo driver)

        // portMAX_DELAY: espera para sempre; só devolve true numa pressão confirmada
        // (bloqueio de 50 ms na ISR + confirmação do nível após 20 ms)
        if (!push_button_wait_press(&id, portMAX_DELAY))
            continue;                           // não devia acontecer; volta a esperar

        // 4. O id tem de ser um button_id_t válido (0..BTN_COUNT-1)
        if (id < 0 || id >= BTN_COUNT) {
            ESP_LOGW(TAG, "Id de botao invalido recebido do driver: %d", id);
            continue;
        }
        button_id_t event = (button_id_t)id;    // valor que vai para a fila (1 byte)

        // 5. Envio não bloqueante (timeout 0): a task nunca fica presa à espera
        //    da task_interface; se a fila estiver cheia o evento perde-se e conta-se
        if (xQueueSend(ctx->button_queue, &event, 0) != pdTRUE) {
            uint32_t drops = count_drop(ctx);   // atualiza diagnóstico
            ESP_LOGW(TAG, "button_queue cheia: %s descartado (drops=%lu)",
                     button_names[event], (unsigned long)drops);
        } else {
            ESP_LOGD(TAG, "Botao %s -> button_queue", button_names[event]);
        }
    }
}
