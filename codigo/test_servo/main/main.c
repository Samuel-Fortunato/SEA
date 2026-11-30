/*
 * main.c - teste do driver dos servos (test_servo).
 *
 * O que o teste faz:
 *   1. Inicializa os 4 servos (GPIO20..23), todos no centro (1500 us).
 *   2. Em ciclo infinito, leva o servo 1 (GPIO20) por 5 posições, de um extremo
 *      ao outro (500, 1000, 1500, 2000 e 2500 us), parando 3 s em cada uma, e
 *      escreve no monitor série o que está a fazer.
 *
 * O que se deve ver: o braço do servo 1 a rodar em 5 passos de ~45 graus e, no
 * monitor, "Testing servo 1 (GPIO20)" seguido de "Pulse: ... us" para cada posição.
 * Se algo falhar, ESP_ERROR_CHECK imprime o erro e o programa pára.
 */

#include <stdio.h>              // printf, para escrever mensagens no monitor série
#include "esp_err.h"            // macro ESP_ERROR_CHECK (pára o programa se uma função devolver erro)
#include "freertos/FreeRTOS.h"  // base do FreeRTOS: macro pdMS_TO_TICKS (converte ms em ticks)
#include "freertos/task.h"      // vTaskDelay (pausa a tarefa durante um certo tempo)
#include "servo.h"              // driver dos servos: servo_channel_config_t, servo_init e servo_set_us

/*
 * app_main
 * O que faz: é a função de arranque do programa no ESP-IDF (equivale ao main()).
 *            Configura e inicializa os servos e faz o servo 1 percorrer as 5
 *            posições de teste para sempre.
 * Parâmetros: nenhum.
 * Retorno: nenhum (nunca chega a sair por causa do while (1)).
 * Passos:
 *   1. Preencher a configuração dos 4 servos e chamar servo_init(): timer de
 *      50 Hz + 4 canais, todos ao centro.
 *   2. Ciclo infinito: para cada servo a testar (por agora só o 1), e para cada
 *      largura da lista pulses[], aplica essa largura e espera 3 s.
 */
void app_main(void)
{
    // channels: configuração de cada servo (um elemento por servo).
    // O índice no array é o número do canal usado em servo_set_us():
    //   canal 0 = GPIO20, 1 = GPIO21, 2 = GPIO22, 3 = GPIO23.
    // min_us/max_us: limites de segurança do impulso; initial_us: posição inicial (centro).
    const servo_channel_config_t channels[] = {
        {.gpio = 20, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = 21, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = 22, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = 23, .min_us = 500, .max_us = 2500, .initial_us = 1500}
    };

    // Passo 1: inicializar os servos. sizeof(channels)/sizeof(channels[0]) é o
    // número de elementos do array (4), calculado pelo compilador.
    // Se falhar, ESP_ERROR_CHECK imprime o erro e pára.
    ESP_ERROR_CHECK(servo_init(channels, sizeof(channels) / sizeof(channels[0])));

    // pulses: lista das larguras de impulso a testar, em microssegundos.
    // 500 = um extremo, 1500 = centro, 2500 = o outro extremo.
    const unsigned pulses[] = {500, 1000, 1500, 2000, 2500};

    // Passo 2: repetir o teste para sempre
    while (1) {
        // i: número do canal do servo a testar (0 = servo 1 em GPIO20).
        // i < 1: por agora só testa o servo 1; mudar para i < 4 para testar os 4 servos.
        for (unsigned i = 0; i < 1; i++) {
            // mostra qual servo está a ser testado (i+1 para começar a contar em 1;
            // o pino vem da própria configuração, channels[i].gpio)
            printf("Testing servo %u (GPIO%d)\n", i+1, channels[i].gpio);
            // j: posição na lista pulses[]. sizeof(pulses)/sizeof(pulses[0]) é o
            // número de elementos da lista (5), calculado pelo compilador.
            for (unsigned j = 0; j < sizeof(pulses)/sizeof(pulses[0]); j++) {
                printf("Pulse: %u us\n", pulses[j]);            // mostra a largura que vai ser aplicada
                ESP_ERROR_CHECK(servo_set_us(i, pulses[j]));    // move o servo i para essa posição
                vTaskDelay(pdMS_TO_TICKS(3000));                // espera 3 s (3000 ms) para se ver
                                                                // o servo parado nessa posição
            }
        }
    }
}