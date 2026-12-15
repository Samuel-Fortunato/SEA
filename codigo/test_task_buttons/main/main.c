/*
 * main.c - teste da task_buttons do firmware_tx (sem o resto do firmware).
 *
 * Compila o ficheiro firmware_tx/main/task_buttons.c tal como está e faz o papel
 * do main.c (Samuel) e da task_interface (Samuel) de forma mínima:
 *   - cria o contexto, a button_queue e a task_buttons como diz o contrato;
 *   - FASE 1 (10 s): NÃO lê a fila. Carregar mais de 16 vezes para a encher:
 *     as pressões a mais devem aparecer como "button_queue cheia" e contar drops.
 *   - FASE 2: esvazia a fila (deve mostrar exatamente 16 eventos, pela ordem em
 *     que foram premidos) e depois imprime cada pressão assim que chega.
 *
 * Ligações (pinout.md): GPIO19 Flaps, 20 Gear, 21 Up, 22 Down, 23 OK; cada botão para GND.
 */

#include <stdio.h>              // printf
#include "freertos/FreeRTOS.h"  // pdMS_TO_TICKS, portMAX_DELAY
#include "freertos/task.h"      // xTaskCreate, vTaskDelay
#include "freertos/queue.h"     // xQueueCreate, xQueueReceive
#include "esp_err.h"            // ESP_ERROR_CHECK
#include "tx_runtime.h"          // tx_context_t, button_id_t, task_buttons(), constantes

/*
 * FILL_PHASE_MS
 * Duração da fase 1 (fila não é lida), em milissegundos.
 */
#define FILL_PHASE_MS 10000

/*
 * ctx
 * Contexto partilhado, como no firmware final. static: existe durante todo o
 * programa (a task recebe um ponteiro para ele). Só se usam button_queue,
 * diagnostics_lock e diagnostics.button_drops neste teste.
 */
static tx_context_t ctx = {
    .diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};

/*
 * names
 * Nome de cada botão para imprimir, indexado pelo button_id_t.
 */
static const char *const names[BTN_COUNT] = {
    [BTN_FLAPS] = "FLAPS", [BTN_GEAR] = "GEAR", [BTN_UP] = "UP",
    [BTN_DOWN] = "DOWN",   [BTN_OK] = "OK",
};

/*
 * read_drops
 * O que faz: lê o contador button_drops dentro de uma secção crítica curta.
 * Parâmetros: nenhum. Devolve: o número de eventos descartados até agora.
 */
static uint32_t read_drops(void)
{
    uint32_t drops;                             // cópia local
    taskENTER_CRITICAL(&ctx.diagnostics_lock);
    drops = ctx.diagnostics.button_drops;
    taskEXIT_CRITICAL(&ctx.diagnostics_lock);
    return drops;
}

/*
 * print_event
 * O que faz: imprime um evento recebido da fila e o total de drops.
 * Parâmetros:
 *   n  - número de ordem do evento (1, 2, 3, ...)
 *   id - id do botão recebido
 * Devolve: nada.
 */
static void print_event(int n, button_id_t id)
{
    printf("Evento %d: %s (id=%d)  drops=%lu\n", n,
           id < BTN_COUNT ? names[id] : "???", (int)id, (unsigned long)read_drops());
}

/*
 * app_main
 * O que faz: prepara o contexto, cria a task_buttons e executa as duas fases do teste.
 * Parâmetros: nenhum. Devolve: nada (nunca termina).
 */
void app_main(void)
{
    // 1. Fila com o tamanho e o tipo de elemento do contrato
    ctx.button_queue = xQueueCreate(TX_BUTTON_QUEUE_LEN, sizeof(button_id_t));
    if (ctx.button_queue == NULL) {
        printf("ERRO: sem memoria para a button_queue\n");
        return;
    }

    // 2. Criar a task com a prioridade e stack do contrato (tx_runtime.h)
    if (xTaskCreate(task_buttons, "buttons", TX_BUTTON_STACK_BYTES, &ctx,
                    TX_BUTTON_PRIORITY, NULL) != pdPASS) {
        printf("ERRO: nao foi possivel criar task_buttons\n");
        return;
    }

    // 3. FASE 1: não ler a fila
    printf("\nFASE 1 (%d s): carrega MAIS de %d vezes nos botoes (fila nao e lida)\n",
           FILL_PHASE_MS / 1000, TX_BUTTON_QUEUE_LEN);
    vTaskDelay(pdMS_TO_TICKS(FILL_PHASE_MS));

    // 4. FASE 2a: esvaziar o que ficou na fila (timeout 0 = não esperar)
    printf("\nFASE 2: eventos guardados na fila (esperado: ate %d):\n", TX_BUTTON_QUEUE_LEN);
    int n = 0;                                  // contador de eventos recebidos
    button_id_t id;                             // evento lido da fila
    while (xQueueReceive(ctx.button_queue, &id, 0) == pdTRUE)
        print_event(++n, id);
    printf("Total na fila: %d, drops: %lu\n", n, (unsigned long)read_drops());

    // 5. FASE 2b: funcionamento normal, cada pressão deve aparecer uma só vez
    printf("\nAgora cada pressao deve aparecer uma vez, com o nome certo:\n");
    for (;;) {
        if (xQueueReceive(ctx.button_queue, &id, portMAX_DELAY) == pdTRUE)
            print_event(++n, id);
    }
}
