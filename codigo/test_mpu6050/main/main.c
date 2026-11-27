#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mpu6050.h"

void app_main(void)
{
    ESP_ERROR_CHECK(mpu6050_init());
    while (1) {
        mpu6050_sample_t s;
        ESP_ERROR_CHECK(mpu6050_read(&s));
        printf("Accel [g] X=%+.3f Y=%+.3f Z=%+.3f | Gyro [deg/s] X=%+.2f Y=%+.2f Z=%+.2f | T=%.1f C\n",
               s.ax, s.ay, s.az, s.gx, s.gy, s.gz, s.temp);
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}
