/*
 * main.c - teste do driver de cinco botões por interrupção.
 *
 *   Botão 1: landing gear (alterna DOWN / UP).
 *   Botão 2: flaps (alterna EXTENDED / RETRACTED).
 *   Botões 3, 4 e 5: navegação num menu (cima, baixo, OK).
 *
 * O teste imprime as pressões E libertações confirmadas, com contadores
 * independentes por botão. Assim é possível testar o debounce:
 * uma pressão longa deve gerar uma única ação; ao largar, um único evento.
 * Dois botões usados em simultâneo devem funcionar independentemente.
 */

#include <stdio.h>              // printf
#include <stdbool.h>            // bool
#include "esp_err.h"            // ESP_ERROR_CHECK
#include "freertos/FreeRTOS.h"  // portMAX_DELAY
#include "push_button.h"        // driver dos botões

/* Índices dos arrays e ids usados nos eventos do driver. */
enum { BTN_GEAR, BTN_FLAPS, BTN_UP, BTN_DOWN, BTN_OK, NUM_BUTTONS };

/* GPIO de cada botão. Manter a correspondência com a ligação elétrica. */
static const gpio_num_t pins[NUM_BUTTONS] = {
    [BTN_GEAR]  = GPIO_NUM_10,
    [BTN_FLAPS] = GPIO_NUM_11,
    [BTN_UP]    = GPIO_NUM_22,
    [BTN_DOWN]  = GPIO_NUM_23,
    [BTN_OK]    = GPIO_NUM_5,
};

/* Nomes usados no monitor série para identificar os eventos. */
static const char *const names[NUM_BUTTONS] = {
    [BTN_GEAR]  = "GEAR",
    [BTN_FLAPS] = "FLAPS",
    [BTN_UP]    = "UP",
    [BTN_DOWN]  = "DOWN",
    [BTN_OK]    = "OK",
};

/* Estruturas persistentes: o driver guarda os ponteiros durante a execução. */
static push_button_t buttons[NUM_BUTTONS];

/* Itens do menu de exemplo e número de elementos do array. */
static const char *const menu_items[] = {
    "Trim", "Servo limits", "Invert channels", "Save config"
};
#define NUM_ITEMS ((int)(sizeof(menu_items) / sizeof(menu_items[0])))

/*
 * Ponto de entrada da aplicação (executado numa tarefa pelo ESP-IDF).
 * O driver tem a sua própria tarefa de debounce, independente desta.
 */
void app_main(void)
{
    // 1. Registar todos os botões antes de ativar as interrupções.
    printf("\nInterrupt button test (debounce: %d ms)\n", PUSH_BUTTON_DEBOUNCE_MS);
    for (int i = 0; i < NUM_BUTTONS; i++) {
        ESP_ERROR_CHECK(push_button_init(&buttons[i], pins[i], i));
        printf("%s: GPIO%d\n", names[i], pins[i]);

        // Um nível baixo no arranque pode ser um botão mantido premido
        // ou uma ligação incorreta (por exemplo, curto-circuito ao GND).
        if (push_button_is_pressed(&buttons[i]))
            printf("WARNING: GPIO%d reads pressed at startup\n", pins[i]);
    }

    // 2. Arrancar o driver depois de todos os pinos estarem configurados.
    ESP_ERROR_CHECK(push_button_start());

    // Estado simulado do avião e do menu. Só as pressões alteram o estado.
    bool gear_down = true;
    bool flaps_out = false;
    int item = 0;

    // Contadores de diagnóstico: uma pressão e libertação normais devem
    // incrementar exatamente uma vez os respetivos contadores.
    unsigned presses[NUM_BUTTONS] = {0};
    unsigned releases[NUM_BUTTONS] = {0};

    printf("Landing gear: %s | Flaps: %s | Menu: > %s\n",
           gear_down ? "DOWN" : "UP",
           flaps_out ? "EXTENDED" : "RETRACTED", menu_items[item]);
    puts("Ready: press, hold, release and combine buttons.");

    uint32_t last_dropped = 0;

    // 3. Esperar por mudanças já confirmadas (sem atrasos nesta tarefa).
    while (true) {
        push_button_event_t event;
        bool received = push_button_wait_event(&event, pdMS_TO_TICKS(1000));

        // Verificar perdas mesmo se não chegarem mais eventos. Os estados
        // físicos podem ser consultados, mas não se inventam ações perdidas.
        uint32_t dropped = push_button_get_dropped_events();
        if (dropped != last_dropped) {
            printf("WARNING: dropped button events=%lu; confirmed states:",
                   (unsigned long)dropped);
            for (int i = 0; i < NUM_BUTTONS; i++)
                printf(" %s=%s", names[i],
                       push_button_get_stable_state(&buttons[i]) ? "PRESSED" : "RELEASED");
            puts("");
            last_dropped = dropped;
        }
        if (!received)
            continue;

        int id = event.id;
        if (id < 0 || id >= NUM_BUTTONS)
            continue;           // proteção antes de indexar os arrays

        if (!event.pressed) {
            releases[id]++;
            printf("[%s GPIO%d] RELEASED | presses=%u releases=%u\n",
                   names[id], pins[id], presses[id], releases[id]);
            continue;           // largar um botão não executa nenhuma ação
        }

        presses[id]++;
        printf("[%s GPIO%d] PRESSED  | presses=%u releases=%u\n",
               names[id], pins[id], presses[id], releases[id]);

        // Executar uma ação apenas na transição confirmada para premido.
        switch (id) {
        case BTN_GEAR:
            gear_down = !gear_down;
            printf("Landing gear -> %s\n", gear_down ? "DOWN" : "UP");
            break;

        case BTN_FLAPS:
            flaps_out = !flaps_out;
            printf("Flaps -> %s\n", flaps_out ? "EXTENDED" : "RETRACTED");
            break;

        case BTN_UP:
            // Sobe no menu; se estiver no primeiro item, salta para o último.
            item = (item + NUM_ITEMS - 1) % NUM_ITEMS;
            printf("Menu UP   -> > %s (%d/%d)\n", menu_items[item], item + 1, NUM_ITEMS);
            break;

        case BTN_DOWN:
            // Desce no menu; do último item volta ao primeiro.
            item = (item + 1) % NUM_ITEMS;
            printf("Menu DOWN -> > %s (%d/%d)\n", menu_items[item], item + 1, NUM_ITEMS);
            break;

        case BTN_OK:
            // No projeto final, entrar no item selecionado no LCD.
            printf("Menu OK   -> selected \"%s\"\n", menu_items[item]);
            break;
        }
    }
}
