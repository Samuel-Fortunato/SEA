#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "servo.h"

void app_main(void)
{
    ESP_ERROR_CHECK(servo_init());
    const unsigned pulses[] = {1500, 1100, 1500, 1900, 1500};
    while (1) {
        for (unsigned i = 0; i < 4; i++) {
            printf("Testing servo %u (GPIO%u)\n", i+1, 20+i);
            for (unsigned j = 0; j < sizeof(pulses)/sizeof(pulses[0]); j++) {
                printf("Pulse: %u us\n", pulses[j]);
                ESP_ERROR_CHECK(servo_set_us(i, pulses[j]));
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
        }
    }
}
