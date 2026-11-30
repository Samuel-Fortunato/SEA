#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "servo.h"

/**
 * @brief Testa os pulsos PWM dos servos através do monitor série
 *
 * Inicializa quatro canais, mas varia apenas o pulso do primeiro.
 */
void app_main(void)
{

    // Config dos quatro canais PWM
    const servo_channel_config_t channels[] = {
        {.gpio = 20, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = 21, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = 22, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = 23, .min_us = 500, .max_us = 2500, .initial_us = 1500}
    };

    ESP_ERROR_CHECK(servo_init(channels, sizeof(channels) / sizeof(channels[0])));

    // Pulsos de teste em us (validar os limites mecânicos antes de usar)
    const unsigned pulses[] = {500, 1000, 1500, 2000, 2500};

    while (1) {

        // Testa apenas o canal 0 (GPIO20)
        // for (unsigned i = 0; i < (sizeof channels / sizeof channels[0]); i++) {
        for (unsigned i = 0; i < 1; i++) {

            printf("Testing servo %u (GPIO%d)\n", i+1, channels[i].gpio);

            for (unsigned j = 0; j < sizeof(pulses)/sizeof(pulses[0]); j++) {
                printf("Pulse: %u us\n", pulses[j]);
                ESP_ERROR_CHECK(servo_set_us(i, pulses[j]));
                vTaskDelay(pdMS_TO_TICKS(3000));
            }
        }
    }
}
