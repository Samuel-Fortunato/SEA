#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "servo.h"

#define FINE_STEP 25
#define COARSE_STEP 100

/**
 * @brief Ajusta o pulso sem ultrapassar os limites configurados
 *
 * @param pulse Pulso atual em us
 * @param step Variação em us (positiva ou negativa)
 * @param config Config do canal selecionado
 * @return Novo pulso em us
 */
static unsigned adjust_pulse(unsigned pulse, int step,
                             const servo_channel_config_t *config)
{
    int next = (int)pulse + step;
    if (next < (int)config->min_us)
        return config->min_us;
    if (next > (int)config->max_us)
        return config->max_us;
    return (unsigned)next;
}

/**
 * @brief Testa os servos ajustando manualmente o PWM através do monitor série
 *
 * Cada canal mantém o último pulso definido, mesmo quando outro é selecionado.
 */
void app_main(void)
{
    // Limites de exploração, não são limites mecânicos já validados
    const servo_channel_config_t channels[] = {
        {.gpio = GPIO_NUM_20, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = GPIO_NUM_21, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = GPIO_NUM_22, .min_us = 500, .max_us = 2500, .initial_us = 1500},
        {.gpio = GPIO_NUM_23, .min_us = 500, .max_us = 2500, .initial_us = 1500}
    };
    const unsigned channel_count = sizeof(channels) / sizeof(channels[0]);
    unsigned pulses[sizeof(channels) / sizeof(channels[0])];

    // Lê teclas sem bloquear, tal como nos testes do joystick e LCD
    int flags = fcntl(STDIN_FILENO, F_GETFL);
    ESP_ERROR_CHECK(flags < 0 ||
                    fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK) < 0
                    ? ESP_FAIL : ESP_OK);

    ESP_ERROR_CHECK(servo_init(channels, channel_count));
    for (unsigned i = 0; i < channel_count; i++)
        pulses[i] = channels[i].initial_us;

    unsigned selected = 0;
    puts("\nServo PWM test (50 Hz)");
    puts("[1-4] Select servo  [-/+] -/+25 us  [[/]] -/+100 us  [r] Reset selected");
    puts("Start at 1500 us; approach the mechanical limits carefully.");
    printf("Servo %u (GPIO%d): %u us\n", selected + 1,
           channels[selected].gpio, pulses[selected]);

    while (1) {
        char key;
        if (read(STDIN_FILENO, &key, 1) != 1) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        // Selecionar outro canal não altera o PWM
        if (key >= '1' && key <= '9' &&
            (unsigned)(key - '1') < channel_count) {
            selected = (unsigned)(key - '1');
        } else {
            unsigned next = pulses[selected];
            switch (key) {
            case '-': next = adjust_pulse(next, -FINE_STEP, &channels[selected]); break;
            case '+':
            case '=': next = adjust_pulse(next, FINE_STEP, &channels[selected]); break;
            case '[': next = adjust_pulse(next, -COARSE_STEP, &channels[selected]); break;
            case ']': next = adjust_pulse(next, COARSE_STEP, &channels[selected]); break;
            case 'r':
            case 'R': next = channels[selected].initial_us; break;
            default: continue;
            }

            // O LEDC continua a gerar PWM em hardware entre alterações
            if (next != pulses[selected]) {
                ESP_ERROR_CHECK(servo_set_us(selected, next));
                pulses[selected] = next;
            }
        }

        printf("Servo %u (GPIO%d): %u us\n", selected + 1,
               channels[selected].gpio, pulses[selected]);
    }
}
