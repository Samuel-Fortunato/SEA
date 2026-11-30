#include <stdint.h>
#include "servo.h"

#include "driver/ledc.h"

#include "driver/gpio.h"
#include "esp_check.h"

#include "esp_log.h"
#include "soc/soc_caps.h"

#define MODE LEDC_LOW_SPEED_MODE /**< Único modo disponível no ESP32-C6 */

#define BITS LEDC_TIMER_14_BIT /**< Resolução de 14 bits (16384 passos) */

#define PERIOD_US 20000U /**< Período PWM de 20 ms (50 Hz) */

// Config individual de cada canal, copiada no init
static servo_channel_config_t config[SOC_LEDC_CHANNEL_NUM];

static unsigned num_channels; // 0 enquanto o driver não estiver inicializado

/**
 * @brief Converte a largura do pulso em duty para o timer LEDC
 *
 * @param pulse Largura do pulso em us
 * @return Duty em passos do timer
 */
static uint32_t pulse_to_duty(unsigned pulse)
{
    // Regra de três, com PERIOD_US/2 para arredondar ao inteiro mais próximo
    return (pulse * (1U << BITS) + PERIOD_US/2) / PERIOD_US;
}

esp_err_t servo_init(const servo_channel_config_t *channels, unsigned channel_count)
{

    ESP_RETURN_ON_FALSE(!num_channels, ESP_ERR_INVALID_STATE, "SERVO", "Servo already initialized");
    ESP_RETURN_ON_FALSE(channels && channel_count > 0 && channel_count <= SOC_LEDC_CHANNEL_NUM,
                        ESP_ERR_INVALID_ARG, "SERVO", "Invalid PWM channel count: %u", channel_count);

    // Valida toda a config antes de mexer no hardware
    for (unsigned i = 0; i < channel_count; i++) {
        const servo_channel_config_t *c = &channels[i];

        ESP_RETURN_ON_FALSE(GPIO_IS_VALID_OUTPUT_GPIO(c->gpio), ESP_ERR_INVALID_ARG, "SERVO",
                            "Invalid output GPIO%d for channel %u", c->gpio, i);

        ESP_RETURN_ON_FALSE(c->min_us > 0 && c->min_us < c->max_us && c->max_us < PERIOD_US &&
                            c->initial_us >= c->min_us && c->initial_us <= c->max_us,
                            ESP_ERR_INVALID_ARG, "SERVO", "Invalid pulse limits or initial pulse for channel %u", i);

        // Não permite GPIO repetidos
        for (unsigned j = 0; j < i; j++) {
            ESP_RETURN_ON_FALSE(c->gpio != channels[j].gpio, ESP_ERR_INVALID_ARG, "SERVO",
                                "Duplicate GPIO%d", c->gpio);
        }
    }

    // Um timer de 50 Hz e 14 bits partilhado por todos os canais
    ledc_timer_config_t t = {
        .speed_mode = MODE, .timer_num = LEDC_TIMER_0,
        .duty_resolution = BITS, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK
    };

    ESP_RETURN_ON_ERROR(ledc_timer_config(&t), "SERVO", "Failed to configure 50 Hz PWM timer");

    // Cada canal começa a gerar PWM com o pulso inicial configurado
    for (unsigned i = 0; i < channel_count; i++) {
        ledc_channel_config_t c = {
            .gpio_num = channels[i].gpio, .speed_mode = MODE, .channel = i,
            .timer_sel = LEDC_TIMER_0, .duty = pulse_to_duty(channels[i].initial_us)
        };

        esp_err_t err = ledc_channel_config(&c);
        if (err != ESP_OK) {
            ESP_LOGE("SERVO", "Failed to configure PWM channel %u (GPIO%d): %s", i, c.gpio_num, esp_err_to_name(err));

            // Para os canais já configurados se falhar a inicialização
            for (unsigned j = 0; j < i; j++) {
                esp_err_t cleanup = ledc_stop(MODE, j, 0);
                if (cleanup != ESP_OK)
                    ESP_LOGE("SERVO", "Failed to stop PWM channel %u: %s", j, esp_err_to_name(cleanup));
            }
            return err;
        }
        config[i] = channels[i];
    }

    // Só marca o driver como inicializado se todos os canais estiverem configurados
    num_channels = channel_count;
    return ESP_OK;
}

esp_err_t servo_set_us(unsigned channel, unsigned pulse)
{

    ESP_RETURN_ON_FALSE(num_channels, ESP_ERR_INVALID_STATE, "SERVO", "Servo not initialized");
    ESP_RETURN_ON_FALSE(channel < num_channels, ESP_ERR_INVALID_ARG, "SERVO",
                        "Invalid channel %u (configured channels: %u)", channel, num_channels);
    ESP_RETURN_ON_FALSE(pulse >= config[channel].min_us && pulse <= config[channel].max_us,
                        ESP_ERR_INVALID_ARG, "SERVO", "Pulse %u us outside channel %u limits (%u-%u us)",
                        pulse, channel, config[channel].min_us, config[channel].max_us);

    // Configura o duty e depois aplica-o ao sinal PWM
    ESP_RETURN_ON_ERROR(ledc_set_duty(MODE, channel, pulse_to_duty(pulse)), "SERVO", "Failed to set PWM duty on channel %u (pulse=%u us)", channel, pulse);

    ESP_RETURN_ON_ERROR(ledc_update_duty(MODE, channel), "SERVO", "Failed to update PWM duty on channel %u", channel);

    return ESP_OK;
}
