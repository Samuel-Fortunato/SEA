#include "buttons.h"
#include "esp_check.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const gpio_num_t pins[] = {19, 20, 21, 22, 23};
static int stable[5], candidate[5], samples[5];
static unsigned pending;
static TaskHandle_t task;

static void button_isr(void *arg)
{
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(task, &wake);
    if (wake) portYIELD_FROM_ISR();
}

esp_err_t buttons_init(void)
{
    task = xTaskGetCurrentTaskHandle();
    gpio_config_t cfg = {
        .pin_bit_mask = (0x1FULL << 19),
        .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_ANYEDGE
    };
    ESP_RETURN_ON_ERROR(gpio_config(&cfg), "BUTTONS", "Failed to configure button GPIOs 19-23");
    ESP_RETURN_ON_ERROR(gpio_install_isr_service(0), "BUTTONS", "Failed to install GPIO interrupt service");
    for (int i = 0; i < 5; i++) {
        stable[i] = candidate[i] = gpio_get_level(pins[i]);
        ESP_RETURN_ON_ERROR(gpio_isr_handler_add(pins[i], button_isr, NULL),
                            "BUTTONS", "Failed to register interrupt handler for GPIO%d", pins[i]);
    }
    return ESP_OK;
}

bool buttons_next(int *pin, int *pressed)
{
    if (!pending) {
        // Interrupt wakes the task; sample at a fixed interval for debounce.
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
        vTaskDelay(pdMS_TO_TICKS(20));
        for (int i = 0; i < 5; i++) {
            int value = gpio_get_level(pins[i]);
            if (value != candidate[i]) {
                candidate[i] = value;
                samples[i] = 1;
            } else if (samples[i] < 2) {
                samples[i]++;
            }
            if (samples[i] >= 2 && stable[i] != candidate[i]) {
                stable[i] = candidate[i];
                pending |= 1U << i;
            }
        }
    }
    for (int i = 0; i < 5; i++) {
        if (pending & (1U << i)) {
            pending &= ~(1U << i);
            *pin = pins[i];
            *pressed = !stable[i];
            return true;
        }
    }
    return false;
}
