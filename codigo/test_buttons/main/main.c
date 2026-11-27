#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "buttons.h"

void app_main(void)
{
    ESP_ERROR_CHECK(buttons_init());
    puts("Press each button (GPIO19-23)");
    while (1) {
        int pin, pressed;
        if (buttons_next(&pin, &pressed))
            printf("GPIO%d: %s\n", pin, pressed ? "PRESSED" : "RELEASED");
    }
}
