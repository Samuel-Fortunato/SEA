#include <stdint.h>
#include "servo.h"
#include "driver/ledc.h"
#include "esp_check.h"
#define MODE LEDC_LOW_SPEED_MODE
#define BITS LEDC_TIMER_14_BIT
#define PERIOD_US 20000U

static uint32_t pulse_to_duty(unsigned pulse)
{
    return (pulse * (1U << BITS) + PERIOD_US/2) / PERIOD_US;
}
esp_err_t servo_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = MODE, .timer_num = LEDC_TIMER_0,
        .duty_resolution = BITS, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&t), "SERVO", "Failed to configure 50 Hz PWM timer");
    for (int i = 0; i < 4; i++) {
        ledc_channel_config_t c = {
            .gpio_num = 20+i, .speed_mode = MODE, .channel = i,
            .timer_sel = LEDC_TIMER_0, .duty = pulse_to_duty(1500)
        };
        ESP_RETURN_ON_ERROR(ledc_channel_config(&c), "SERVO", "Failed to configure PWM channel %d (GPIO%d)", i, c.gpio_num);
    }
    return ESP_OK;
}
esp_err_t servo_set_us(unsigned channel, unsigned pulse)
{
    ESP_RETURN_ON_FALSE(channel < 4 && pulse >= 500 && pulse <= 2500, ESP_ERR_INVALID_ARG, "SERVO",
                        "Invalid channel %u or pulse %u us (expected channel 0-3, pulse 500-2500 us)", channel, pulse);
    ESP_RETURN_ON_ERROR(ledc_set_duty(MODE, channel, pulse_to_duty(pulse)), "SERVO", "Failed to set PWM duty on channel %u (pulse=%u us)", channel, pulse);
    ESP_RETURN_ON_ERROR(ledc_update_duty(MODE, channel), "SERVO", "Failed to update PWM duty on channel %u", channel);
    return ESP_OK;
}
