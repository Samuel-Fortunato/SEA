/*
 * main.c - teste do driver push_button: 5 botões por interrupção.
 *   Botão 1: landing gear (cada pressão alterna DOWN / UP)
 *   Botão 2: flaps        (cada pressão alterna EXTENDED / RETRACTED)
 *   Botões 3, 4, 5: navegação num menu (cima, baixo, OK). No projeto final o menu
 *   será desenhado no LCD; neste teste só se imprime no monitor série.
 */

#include <stdio.h>              // printf, para escrever no monitor série
#include <stdbool.h>            // tipo bool
#include "esp_err.h"            // ESP_ERROR_CHECK (pára o programa se uma função devolver erro)
#include "freertos/FreeRTOS.h"  // base do FreeRTOS (portMAX_DELAY)
#include "freertos/task.h"      // tarefas do FreeRTOS (app_main corre numa tarefa)
#include "push_button.h"        // driver dos botões

/*
 * Índice de cada botão. Usa-se como posição nos arrays pins[] e buttons[] e também
 * como id dado ao driver, para saber qual foi premido.
 * NUM_BUTTONS fica automaticamente com o número de botões (5), porque é o último.
 */
enum { BTN_GEAR, BTN_FLAPS, BTN_UP, BTN_DOWN, BTN_OK, NUM_BUTTONS };

/*
 * pins
 * GPIO de cada botão, indexado pelo enum acima. Para trocar um pino, basta mudar aqui.
 * const: é só de leitura. static: só visível neste ficheiro.
 */
static const gpio_num_t pins[NUM_BUTTONS] = {
    [BTN_GEAR]  = GPIO_NUM_19,
    [BTN_FLAPS] = GPIO_NUM_20,
    [BTN_UP]    = GPIO_NUM_21,
    [BTN_DOWN]  = GPIO_NUM_22,
    [BTN_OK]    = GPIO_NUM_23,
};

/*
 * buttons
 * Uma estrutura do driver (push_button_t) por botão. É static (global) e não local,
 * porque a ISR do driver usa estas estruturas durante todo o programa.
 */
static push_button_t buttons[NUM_BUTTONS];

/*
 * menu_items
 * Textos dos itens do menu de exemplo (array de strings só de leitura).
 */
static const char *menu_items[] = { "Trim", "Servo limits", "Invert channels", "Save config" };

/*
 * NUM_ITEMS
 * Número de itens do menu, calculado automaticamente:
 * tamanho do array inteiro / tamanho de um elemento.
 * (int): para comparar/calcular com variáveis int sem avisos do compilador.
 */
#define NUM_ITEMS ((int)(sizeof(menu_items) / sizeof(menu_items[0])))

/*
 * app_main
 * O que faz: ponto de entrada do programa no ESP-IDF (é chamada automaticamente no arranque).
 *   1. Inicializa os 5 botões.
 *   2. Imprime o estado inicial.
 *   3. Fica em ciclo à espera de pressões e reage a cada uma.
 * Parâmetros: nenhum. Devolve: nada (nunca termina).
 */
void app_main(void)
{
    // 1. Inicializar cada botão; o id dado ao driver é o índice i (= valor do enum)
    for (int i = 0; i < NUM_BUTTONS; i++) {
        ESP_ERROR_CHECK(push_button_init(&buttons[i], pins[i], i));
        // Premido logo no arranque = botão mal ligado (ex.: rodado 90° na breadboard,
        // com as pernas sempre em contacto)
        if (push_button_is_pressed(&buttons[i]))
            printf("WARNING: GPIO%d reads pressed at startup (check wiring)\n", pins[i]);
    }

    // Estado das funções do avião e do menu
    bool gear_down = true;      // true = trem de aterragem em baixo (começa em baixo)
    bool flaps_out = false;     // true = flaps estendidos (começam recolhidos)
    int item = 0;               // índice do item do menu selecionado (0 = primeiro)

    // 2. Mostrar os pinos usados e o estado inicial
    printf("Interrupt button test: gear GPIO%d, flaps GPIO%d, menu up/down/ok GPIO%d/%d/%d\n",
           pins[BTN_GEAR], pins[BTN_FLAPS], pins[BTN_UP], pins[BTN_DOWN], pins[BTN_OK]);
    printf("Landing gear: %s | Flaps: %s | Menu: > %s\n", gear_down ? "DOWN" : "UP",
           flaps_out ? "EXTENDED" : "RETRACTED", menu_items[item]);

    // 3. Ciclo principal (infinito)
    while (1) {
        int id;                 // id do botão premido, preenchido por push_button_wait_press
        // Bloqueia aqui até alguém carregar num botão: enquanto ninguém carrega,
        // esta tarefa não corre e não gasta CPU.
        if (!push_button_wait_press(&id, portMAX_DELAY))
            continue;           // sem pressão válida (não acontece com portMAX_DELAY)

        // Reagir conforme o botão premido
        switch (id) {
        case BTN_GEAR:
            gear_down = !gear_down;                          // toggle: inverte o estado
            printf("Landing gear -> %s\n", gear_down ? "DOWN" : "UP");
            break;
        case BTN_FLAPS:
            flaps_out = !flaps_out;                          // toggle: inverte o estado
            printf("Flaps -> %s\n", flaps_out ? "EXTENDED" : "RETRACTED");
            break;
        case BTN_UP:
            // Sobe um item; do primeiro salta para o último (+ NUM_ITEMS evita resto negativo)
            item = (item + NUM_ITEMS - 1) % NUM_ITEMS;
            printf("Menu UP   -> > %s (%d/%d)\n", menu_items[item], item + 1, NUM_ITEMS);
            break;
        case BTN_DOWN:
            // Desce um item; do último volta ao primeiro
            item = (item + 1) % NUM_ITEMS;
            printf("Menu DOWN -> > %s (%d/%d)\n", menu_items[item], item + 1, NUM_ITEMS);
            break;
        case BTN_OK:
            // No projeto final: entrar no item selecionado. Aqui só se imprime.
            printf("Menu OK   -> selected \"%s\"\n", menu_items[item]);
            break;
        }
    }
}
