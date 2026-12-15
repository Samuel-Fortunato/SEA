/*
 * main.c - teste da task_diagnostics do firmware_rx (só a placa, nada ligado).
 *
 * Compila o ficheiro firmware_rx/main/task_diagnostics.c tal como está. Este
 * main faz o papel da task de atuação e do callback de receção, mexendo nos
 * contadores de ctx.diagnostics com valores conhecidos durante 5 s:
 *   - 0-1 s: link WAITING, servos a 1500 us;
 *   - 1-3 s: link CONNECTED, PWM a variar, last_control_us sempre atualizado;
 *   - 3-5 s: link FAILSAFE (control_lost = 1), servos a 1500 us.
 *   Todos os 100 ms: received += 5. Todos os 500 ms: invalid += 1, queue_drops += 1.
 *
 * O que ver no monitor: uma linha "[RX] link=..." e uma "[RX] received=..." por
 * segundo; a partir do 2.º relatório, (+50) em received e (+2) em invalid/drops; "last_control" a
 * crescer depois dos 3 s; "queue=3/16" sempre (a fila não é consumida).
 * No fim o teste confirma automaticamente que a fila ficou intacta e que a stack chega.
 */
#include <stdio.h>          // printf, puts
#include <string.h>         // memset
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_err.h"        // ESP_ERROR_CHECK
#include "esp_timer.h"      // esp_timer_get_time
#include "rx_runtime.h"      // rx_context_t, task_diagnostics, constantes

/*
 * QUEUED_PACKETS
 * Pacotes deixados na rx_queue; a task de diagnóstico não os pode retirar.
 */
#define QUEUED_PACKETS 3

/*
 * MIN_FREE_STACK_BYTES
 * Margem mínima de stack livre aceite para a task de diagnóstico.
 */
#define MIN_FREE_STACK_BYTES 512

/*
 * ctx
 * Contexto partilhado, como no firmware final.
 */
static rx_context_t ctx = {
    .diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};

/*
 * app_main
 * O que faz: prepara o contexto, cria a task_diagnostics, simula 5 s de
 *   funcionamento e verifica a fila e a stack.
 * Parâmetros: nenhum. Devolve: nada.
 */
void app_main(void)
{
    // 1. Fila com alguns pacotes (o diagnóstico só os pode contar)
    ctx.rx_queue = xQueueCreate(RX_QUEUE_LEN, sizeof(rx_packet_t));
    if (!ctx.rx_queue)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    rx_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    for (int i = 0; i < QUEUED_PACKETS; i++)
        xQueueSend(ctx.rx_queue, &packet, 0);

    // 2. Estado inicial: à espera, servos ao centro
    for (unsigned s = 0; s < SERVO_COUNT; s++)
        ctx.diagnostics.pwm_us[s] = 1500;
    ctx.diagnostics.link = RX_WAITING;
    ctx.diagnostics.last_rssi = -50;

    TaskHandle_t handle = NULL;     // handle da task (para medir a stack)
    if (xTaskCreate(task_diagnostics, "diagnostics", RX_DIAGNOSTICS_STACK_BYTES, &ctx,
                    RX_DIAGNOSTICS_PRIORITY, &handle) != pdPASS)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);

    puts("\n---------- RX diagnostics test (5 s) ----------");

    // 3. Simular 5 s de funcionamento, em passos de 100 ms
    for (int step = 1; step <= 50; step++) {
        vTaskDelay(pdMS_TO_TICKS(100));

        taskENTER_CRITICAL(&ctx.diagnostics_lock);
        ctx.diagnostics.received += 5;
        if (step % 5 == 0) {
            ctx.diagnostics.invalid++;
            ctx.diagnostics.queue_drops++;
        }
        if (step > 10 && step <= 30) {          // 1-3 s: ligação ativa
            ctx.diagnostics.link = RX_CONNECTED;
            ctx.diagnostics.last_control_us = esp_timer_get_time();
            ctx.diagnostics.pwm_us[0] = 1000 + 50 * (step - 10);
            ctx.diagnostics.pwm_us[3] = 2000 - 50 * (step - 10);
            ctx.diagnostics.last_rssi = -40 - step % 10;
        } else if (step == 31) {                // 3 s: perda de ligação
            ctx.diagnostics.link = RX_FAILSAFE;
            ctx.diagnostics.control_lost++;
            for (unsigned s = 0; s < SERVO_COUNT; s++)
                ctx.diagnostics.pwm_us[s] = 1500;
        }
        taskEXIT_CRITICAL(&ctx.diagnostics_lock);
    }
    vTaskDelay(pdMS_TO_TICKS(600));     // deixar sair o último relatório

    // 4. Verificações automáticas
    unsigned waiting = (unsigned)uxQueueMessagesWaiting(ctx.rx_queue);
    unsigned free_stack = (unsigned)uxTaskGetStackHighWaterMark(handle);   // em bytes no ESP-IDF
    bool queue_ok = waiting == QUEUED_PACKETS;
    bool stack_ok = free_stack >= MIN_FREE_STACK_BYTES;

    puts("\n-----------------------------------------------");
    printf("RX queue not consumed (%u/%d packets): %s\n", waiting, QUEUED_PACKETS,
           queue_ok ? "PASS" : "FAIL");
    printf("Diagnostics stack free %u bytes (>= %d): %s\n", free_stack,
           MIN_FREE_STACK_BYTES, stack_ok ? "PASS" : "FAIL");
    puts("Check by eye: one report per second, received +50, invalid/drops +2,");
    puts("link WAITING -> CONNECTED -> FAILSAFE, lost=1 after 3 s.");
    printf("TEST RESULT: %s\n", queue_ok && stack_ok ? "PASS" : "FAIL");
}
