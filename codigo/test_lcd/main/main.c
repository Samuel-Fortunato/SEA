#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"

void app_main(void)
{
    ESP_ERROR_CHECK(lcd_init());
    ESP_ERROR_CHECK(lcd_line(0, "SEA - LCD test"));
    ESP_ERROR_CHECK(lcd_line(1, "ABCDEFGHIJKLMNOPQRST"));
    ESP_ERROR_CHECK(lcd_line(2, "01234567890123456789"));
    unsigned n = 0;
    while (1) {
        char line[21];
        snprintf(line, sizeof(line), "Counter: %u", n++);
        ESP_ERROR_CHECK(lcd_line(3, line));
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
