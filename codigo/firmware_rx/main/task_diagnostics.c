/*
 * task_diagnostics.c - diagnóstico do RX a 1 Hz.
 *
 * Responsabilidade (Diogo-tarefas.md, ponto 6):
 *   Publicar no monitor série, a cada DIAGNOSTICS_PERIOD_MS (1000 ms), um
 *   snapshot de ctx->diagnostics: estado da ligação, PWM dos 4 servos, contadores
 *   e RSSI. NÃO consome a rx_queue (só espreita quantos pacotes estão à espera).
 *
 * Contrato (contratos-firmware.md / rx_runtime.h):
 *   - Prioridade RX_DIAGNOSTICS_PRIORITY (1), stack RX_DIAGNOSTICS_STACK_BYTES.
 *   - Copia ctx->diagnostics numa secção crítica curta e imprime FORA dela.
 *   - Mostra também quantos eventos de cada contador aconteceram no último
 *     segundo (diferença para o snapshot anterior), o que facilita ver perdas.
 */
#include <stdio.h>          // printf
#include <inttypes.h>       // PRIu32, PRId64
#include "esp_timer.h"      // esp_timer_get_time
#include "rx_runtime.h"      // rx_context_t, rx_diagnostics_t, DIAGNOSTICS_PERIOD_MS

/*
 * link_names
 * Texto de cada estado da ligação, indexado por rx_link_state_t.
 */
static const char *const link_names[] = {
    [RX_WAITING] = "WAITING",
    [RX_CONNECTED] = "CONNECTED",
    [RX_FAILSAFE] = "FAILSAFE",
};

/*
 * snapshot
 * O que faz: copia ctx->diagnostics de forma consistente (secção crítica curta).
 * Parâmetros:
 *   ctx - contexto partilhado.
 *   out - [saída] cópia.
 * Devolve: nada.
 */
static void snapshot(rx_context_t *ctx, rx_diagnostics_t *out)
{
    taskENTER_CRITICAL(&ctx->diagnostics_lock);
    *out = ctx->diagnostics;
    taskEXIT_CRITICAL(&ctx->diagnostics_lock);
}

/*
 * task_diagnostics
 * O que faz: task do FreeRTOS que imprime o diagnóstico do RX a 1 Hz.
 * Parâmetros:
 *   arg - ponteiro para o rx_context_t partilhado.
 * Devolve: nada; nunca termina (apaga-se se o contexto for NULL).
 * Passos (a cada período):
 *   1. Tirar um snapshot dos contadores.
 *   2. Ler quantos pacotes estão na fila (uxQueueMessagesWaiting não os retira).
 *   3. Calcular a idade do último CONTROL (ou "-" se ainda não houve nenhum).
 *   4. Imprimir duas linhas: estado/PWM e contadores totais (+ no último segundo).
 *   5. Esperar até ao próximo período com vTaskDelayUntil (período fixo).
 */
void task_diagnostics(void *arg)
{
    rx_context_t *ctx = (rx_context_t *)arg;
    if (ctx == NULL) {
        vTaskDelete(NULL);
        return;
    }

    rx_diagnostics_t prev = { 0 };                  // snapshot anterior (para as diferenças)
    TickType_t last_wake = xTaskGetTickCount();     // referência do período

    for (;;) {
        // 1.
        rx_diagnostics_t d;
        snapshot(ctx, &d);

        // 2.
        unsigned queued = ctx->rx_queue ? (unsigned)uxQueueMessagesWaiting(ctx->rx_queue) : 0;

        // 3.
        int64_t age_ms = d.last_control_us > 0 ?
                         (esp_timer_get_time() - d.last_control_us) / 1000 : -1;

        // 4.
        printf("[RX] link=%s pwm=%u/%u/%u/%u us rssi=%d dBm last_control=",
               d.link <= RX_FAILSAFE ? link_names[d.link] : "?",
               (unsigned)d.pwm_us[0], (unsigned)d.pwm_us[1],
               (unsigned)d.pwm_us[2], (unsigned)d.pwm_us[3], (int)d.last_rssi);
        if (age_ms < 0)
            printf("-\n");
        else
            printf("%" PRId64 " ms ago\n", age_ms);

        printf("[RX] received=%" PRIu32 " (+%" PRIu32 ") invalid=%" PRIu32 " (+%" PRIu32 ")"
               " drops=%" PRIu32 " (+%" PRIu32 ") lost=%" PRIu32 " config_err=%" PRIu32
               " queue=%u/%d\n",
               d.received, d.received - prev.received,
               d.invalid, d.invalid - prev.invalid,
               d.queue_drops, d.queue_drops - prev.queue_drops,
               d.control_lost, d.config_errors, queued, RX_QUEUE_LEN);

        prev = d;

        // 5.
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(DIAGNOSTICS_PERIOD_MS));
    }
}
