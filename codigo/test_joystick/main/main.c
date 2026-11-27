#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "joystick.h"

void app_main(void)
{
    ESP_ERROR_CHECK(joystick_init());
    while (1) {
        int a[4];
        ESP_ERROR_CHECK(joystick_read(a));
        printf("J1 X=%4d Y=%4d | J2 X=%4d Y=%4d\n",
               a[0], a[1], a[2], a[3]);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
