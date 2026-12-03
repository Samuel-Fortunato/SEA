/*
 * push_button.c - debounce por interrupção e máquina de estados.
 *
 * Cada flanco (subida ou descida) atualiza o instante da última mudança
 * e acorda uma tarefa FreeRTOS. A ISR não espera, não imprime e não põe
 * flancos individuais numa fila (um único botão pode gerar muitos flancos).
 *
 * A tarefa confirma uma mudança quando o nível candidato é diferente
 * do estado estável e não houve flancos durante o tempo de debounce.
 * Só as mudanças confirmadas são enviadas para a fila da aplicação.
 */

#include "push_button.h"
#include <stddef.h>             // NULL, size_t
#include <stdint.h>             // int64_t (tempo em microssegundos)
#include "esp_check.h"          // ESP_RETURN_ON_ERROR / ESP_RETURN_ON_FALSE
#include "esp_pm.h"             // bloqueio de light sleep
#include "esp_log.h"            // ESP_LOGW
#include "esp_timer.h"          // esp_timer_get_time()
#include "freertos/queue.h"     // fila de eventos confirmados
#include "freertos/task.h"      // tarefa e notificações diretas

#define TAG "PUSH_BUTTON"
#define MAX_BUTTONS GPIO_NUM_MAX    // no máximo um botão por GPIO
#define EVENT_QUEUE_LENGTH 32       // eventos confirmados em espera
#define TASK_STACK_SIZE 3072        // tamanho da pilha em bytes (ESP-IDF)
#define TASK_PRIORITY 5
#define OVERFLOW_LOG_INTERVAL_US 1000000
#define DEBOUNCE_US ((int64_t)PUSH_BUTTON_DEBOUNCE_MS * 1000)

/*
 * Estado interno de UM botão:
 *   stable_pressed    - último estado confirmado e comunicado à aplicação;
 *   candidate_pressed - nível observado que se pretende confirmar;
 *   candidate_since_us - instante a partir do qual se conta a estabilidade;
 *   last_edge_us      - instante do último flanco observado pela ISR.
 *
 * O candidato pertence à tarefa de debounce. O estado estável, o contador
 * de perdas e last_edge_us são protegidos pela mesma secção crítica.
 */
typedef struct {
    push_button_t *button;
    bool stable_pressed;
    bool candidate_pressed;
    int64_t candidate_since_us;
    int64_t last_edge_us;
} button_state_t;

/* Todos os registos são feitos antes de arrancar a tarefa de debounce. */
static button_state_t states[MAX_BUTTONS];
static size_t button_count;
static QueueHandle_t event_queue;
static TaskHandle_t debounce_task;
static bool started;
#if CONFIG_PM_ENABLE
static esp_pm_lock_handle_t sleep_lock;
#endif
static uint32_t dropped_events;   // total de eventos perdidos (saturado)
static int64_t last_overflow_log_us = -OVERFLOW_LOG_INTERVAL_US;

/*
 * Protege a leitura/escrita do timestamp de 64 bits, que não é atómica
 * num ESP32-C6 (processador de 32 bits). Também permite ler o timestamp
 * e o nível do GPIO juntos, sem uma ISR a alterar o timestamp a meio.
 */
static portMUX_TYPE edge_lock = portMUX_INITIALIZER_UNLOCKED;

/*
 * ISR executada em ambos os flancos do GPIO.
 * Regista o último flanco, mesmo que seja bouncing. Uma notificação
 * direta basta para acordar a tarefa: não precisamos de guardar todos
 * os flancos, apenas o mais recente de cada botão.
 *
 * wake torna-se pdTRUE se a notificação acordar uma tarefa de maior
 * prioridade; nesse caso pede-se uma troca de contexto ao sair da ISR.
 */
static void button_isr(void *arg)
{
    button_state_t *state = arg;

    portENTER_CRITICAL_ISR(&edge_lock);
    state->last_edge_us = esp_timer_get_time();
    portEXIT_CRITICAL_ISR(&edge_lock);

    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(debounce_task, &wake);
    if (wake == pdTRUE)
        portYIELD_FROM_ISR();
}

/*
 * Converte o tempo restante em ticks, arredondando para cima.
 * Um timeout pode terminar ligeiramente antes do prazo em microssegundos
 * devido à fase do tick. A tarefa verifica sempre o relógio de novo,
 * portanto nunca confirma apenas porque o timeout do FreeRTOS terminou.
 */
static TickType_t remaining_ticks(int64_t remaining_us)
{
    return (TickType_t)((remaining_us * configTICK_RATE_HZ + 999999) / 1000000);
}

/*
 * Atualiza a máquina de estados de UM botão.
 * Devolve quantos ticks faltam para a próxima confirmação, ou
 * portMAX_DELAY se não existir uma mudança por confirmar.
 *
 * Exemplo (estado estável = solto):
 *   1 -> 0: candidato = premido; começa a contagem.
 *   0 -> 1 -> 0: bouncing; o último flanco reinicia a contagem.
 *   20 ms sem flancos: premido passa a ser o estado estável.
 *   Enquanto estiver premido, não são enviados mais eventos.
 *   Ao largar, aplica-se o mesmo processo no sentido inverso.
 */
static TickType_t update_button(button_state_t *state)
{
    // Capturar o timestamp e nível sem a ISR alterar os dados a meio.
    portENTER_CRITICAL(&edge_lock);
    bool raw_pressed = push_button_is_pressed(state->button);
    int64_t last_edge = state->last_edge_us;
    int64_t now = esp_timer_get_time();
    portEXIT_CRITICAL(&edge_lock);

    // Se o nível mudou, iniciar um novo candidato a partir desta leitura.
    // Mesmo que tenha voltado ao candidato anterior entre duas leituras,
    // a ISR registou o flanco mais recente e reinicia a contagem.
    if (raw_pressed != state->candidate_pressed) {
        state->candidate_pressed = raw_pressed;
        state->candidate_since_us = now;
    } else if (last_edge > state->candidate_since_us) {
        state->candidate_since_us = last_edge;
    }

    // Voltou ao estado já confirmado: não existe nenhuma mudança pendente.
    if (state->candidate_pressed == state->stable_pressed)
        return portMAX_DELAY;

    // Ainda não ficou estável durante tempo suficiente: tentar mais tarde.
    int64_t remaining = DEBOUNCE_US - (now - state->candidate_since_us);
    if (remaining > 0)
        return remaining_ticks(remaining);

    // O novo estado foi confirmado. Atualizar antes de enviar o evento
    // para que um botão mantido premido não gere eventos repetidos.
    portENTER_CRITICAL(&edge_lock);
    state->stable_pressed = state->candidate_pressed;
    portEXIT_CRITICAL(&edge_lock);
    push_button_event_t event = {
        .id = state->button->id,
        .pressed = state->stable_pressed,
    };

    // Não bloquear o debounce dos outros botões se a aplicação for lenta.
    // Se a fila encher, perde-se este evento (não o estado do botão)
    // e o aviso no monitor série permite detetar o problema.
    if (xQueueSend(event_queue, &event, 0) != pdTRUE) {
        // Preservar a ordem dos eventos já aceites: descartar o mais recente.
        // Saturar o contador para nunca esconder uma perda por overflow.
        portENTER_CRITICAL(&edge_lock);
        if (dropped_events != UINT32_MAX)
            dropped_events++;
        uint32_t total = dropped_events;
        portEXIT_CRITICAL(&edge_lock);

        // Limitar os avisos a um por segundo para não agravar a sobrecarga.
        int64_t time = esp_timer_get_time();
        if (time - last_overflow_log_us >= OVERFLOW_LOG_INTERVAL_US) {
            last_overflow_log_us = time;
            ESP_LOGW(TAG, "Event queue full; dropped total=%lu", (unsigned long)total);
        }
    }

    return portMAX_DELAY;
}

/*
 * Tarefa partilhada por todos os botões.
 * Verifica todos os estados sem atrasos individuais e dorme até ao
 * primeiro prazo pendente ou até uma interrupção a acordar.
 * Sem mudanças pendentes, dorme indefinidamente: não há polling contínuo.
 */
static void debounce_worker(void *arg)
{
    (void)arg;

    // A primeira notificação chega após ativar as interrupções (ou de uma ISR).
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    while (true) {
        TickType_t wait = portMAX_DELAY;

        for (size_t i = 0; i < button_count; i++) {
            TickType_t next = update_button(&states[i]);
            if (next < wait)
                wait = next;    // escolher o prazo mais próximo de todos
        }

        // pdTRUE limpa a contagem de notificações: basta saber que ocorreu
        // pelo menos um flanco. Uma notificação recebida durante o ciclo
        // fica pendente e faz esta chamada regressar imediatamente.
        ulTaskNotifyTake(pdTRUE, wait);
    }
}

/* Registar um botão antes de arrancar o driver (ver push_button.h). */
esp_err_t push_button_init(push_button_t *btn, gpio_num_t pin, int id)
{
    ESP_RETURN_ON_FALSE(!started, ESP_ERR_INVALID_STATE, TAG,
                        "Driver already started");
    ESP_RETURN_ON_FALSE(btn != NULL && GPIO_IS_VALID_GPIO(pin),
                        ESP_ERR_INVALID_ARG, TAG, "Invalid button or GPIO");
    ESP_RETURN_ON_FALSE(button_count < MAX_BUTTONS, ESP_ERR_NO_MEM, TAG,
                        "Too many buttons");

    // Não permitir dois botões no mesmo GPIO, com o mesmo id ou estrutura.
    for (size_t i = 0; i < button_count; i++) {
        push_button_t *other = states[i].button;
        ESP_RETURN_ON_FALSE(other != btn && other->pin != pin && other->id != id,
                            ESP_ERR_INVALID_ARG, TAG, "Duplicate button");
    }

    gpio_config_t config = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,   // só ativar quando a tarefa existir
    };
    ESP_RETURN_ON_ERROR(gpio_config(&config), TAG, "GPIO configuration failed");

    btn->pin = pin;
    btn->id = id;
    states[button_count++].button = btn;
    return ESP_OK;
}

/*
 * Arranque em separado: a lista de botões fica fixa antes de a ISR e a
 * tarefa começarem a usá-la. Assim não há alterações concorrentes à lista.
 */
esp_err_t push_button_start(void)
{
    ESP_RETURN_ON_FALSE(!started && button_count != 0,
                        ESP_ERR_INVALID_STATE, TAG, "Invalid driver state");

    // Outro componente pode já ter instalado o serviço de interrupções.
    esp_err_t err = gpio_install_isr_service(0);
    ESP_RETURN_ON_FALSE(err == ESP_OK || err == ESP_ERR_INVALID_STATE,
                        err, TAG, "GPIO ISR service installation failed");

    event_queue = xQueueCreate(EVENT_QUEUE_LENGTH, sizeof(push_button_event_t));
    ESP_RETURN_ON_FALSE(event_queue != NULL, ESP_ERR_NO_MEM, TAG,
                        "Event queue allocation failed");

    // O nível inicial é a referência, não um evento da aplicação.
    for (size_t i = 0; i < button_count; i++) {
        button_state_t *state = &states[i];
        bool pressed = push_button_is_pressed(state->button);
        state->stable_pressed = pressed;
        state->candidate_pressed = pressed;
        state->candidate_since_us = esp_timer_get_time();
        state->last_edge_us = state->candidate_since_us;
    }

#if CONFIG_PM_ENABLE
    // Os flancos GPIO não são fontes de wake-up em light sleep. Até existir
    // suporte validado para acordar em ambas as transições, impedir sleep
    // automático enquanto o driver estiver ativo. DFS continua disponível.
    err = esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "push_button", &sleep_lock);
    if (err == ESP_OK)
        err = esp_pm_lock_acquire(sleep_lock);
    if (err != ESP_OK) {
        if (sleep_lock != NULL)
            esp_pm_lock_delete(sleep_lock);
        sleep_lock = NULL;
        vQueueDelete(event_queue);
        event_queue = NULL;
        return err;
    }
#endif

    // Criar a tarefa antes de ativar qualquer interrupção.
    if (xTaskCreate(debounce_worker, "button_debounce", TASK_STACK_SIZE,
                    NULL, TASK_PRIORITY, &debounce_task) != pdPASS) {
#if CONFIG_PM_ENABLE
        esp_pm_lock_release(sleep_lock);
        esp_pm_lock_delete(sleep_lock);
        sleep_lock = NULL;
#endif
        vQueueDelete(event_queue);
        event_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    size_t registered = 0;
    for (size_t i = 0; i < button_count; i++) {
        gpio_num_t pin = states[i].button->pin;

        err = gpio_isr_handler_add(pin, button_isr, &states[i]);
        if (err != ESP_OK)
            goto fail;
        registered++;

        // Tanto a pressão como a libertação, incluindo o bouncing,
        // precisam de reiniciar o tempo de debounce.
        err = gpio_set_intr_type(pin, GPIO_INTR_ANYEDGE);
        if (err != ESP_OK)
            goto fail;
        err = gpio_intr_enable(pin);
        if (err != ESP_OK)
            goto fail;
    }

    started = true;
    xTaskNotifyGive(debounce_task);   // primeira verificação de todos os pinos
    return ESP_OK;

fail:
    // Desligar todas as ISRs instaladas antes de apagar a tarefa que notificam.
    for (size_t i = 0; i < registered; i++) {
        gpio_num_t pin = states[i].button->pin;
        gpio_intr_disable(pin);
        gpio_set_intr_type(pin, GPIO_INTR_DISABLE);
        gpio_isr_handler_remove(pin);
    }
    vTaskDelete(debounce_task);
    debounce_task = NULL;
#if CONFIG_PM_ENABLE
    esp_pm_lock_release(sleep_lock);
    esp_pm_lock_delete(sleep_lock);
    sleep_lock = NULL;
#endif
    vQueueDelete(event_queue);
    event_queue = NULL;
    return err;
}

/* Receber um evento já confirmado, sem executar debounce nesta tarefa. */
bool push_button_wait_event(push_button_event_t *event, TickType_t timeout)
{
    if (!started || event == NULL)
        return false;

    return xQueueReceive(event_queue, event, timeout) == pdTRUE;
}

/*
 * Variante para aplicações que só precisam de pressões.
 * O FreeRTOS calcula o tempo restante após cada libertação descartada,
 * incluindo a eventual passagem do contador de ticks pelo seu valor máximo.
 */
bool push_button_wait_press(int *id, TickType_t timeout)
{
    if (!started || id == NULL)
        return false;

    TimeOut_t start;
    vTaskSetTimeOutState(&start);
    push_button_event_t event;

    while (push_button_wait_event(&event, timeout)) {
        if (event.pressed) {
            *id = event.id;
            return true;
        }

        // Um timeout de zero permite consultar apenas os eventos já na fila.
        // Para os restantes, não renovar a espera a cada libertação.
        if (timeout != 0 && timeout != portMAX_DELAY &&
            xTaskCheckForTimeOut(&start, &timeout) == pdTRUE)
            return false;
    }
    return false;
}

/* Leitura instantânea, com lógica invertida devido ao pull-up. */
bool push_button_is_pressed(const push_button_t *btn)
{
    return btn != NULL && gpio_get_level(btn->pin) == 0;
}

/* Total de eventos descartados desde o arranque (leitura entre tarefas). */
uint32_t push_button_get_dropped_events(void)
{
    portENTER_CRITICAL(&edge_lock);
    uint32_t total = dropped_events;
    portEXIT_CRITICAL(&edge_lock);
    return total;
}

/* Consultar o estado confirmado, mesmo se o evento correspondente se perdeu. */
bool push_button_get_stable_state(const push_button_t *btn)
{
    if (!started || btn == NULL)
        return false;

    for (size_t i = 0; i < button_count; i++) {
        if (states[i].button == btn) {
            portENTER_CRITICAL(&edge_lock);
            bool pressed = states[i].stable_pressed;
            portEXIT_CRITICAL(&edge_lock);
            return pressed;
        }
    }
    return false;
}
