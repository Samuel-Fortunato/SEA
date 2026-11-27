#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <inttypes.h>
#include "nvs.h"
#include "nvs_flash.h"

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    nvs_handle_t nvs;
    ESP_ERROR_CHECK(nvs_open("sea_test", NVS_READWRITE, &nvs));
    uint32_t count = 0;
    esp_err_t e = nvs_get_u32(nvs, "boots", &count);
    if (e != ESP_ERR_NVS_NOT_FOUND) ESP_ERROR_CHECK(e);
    printf("Previous counter: %" PRIu32 "\n", count);
    ++count;
    ESP_ERROR_CHECK(nvs_set_u32(nvs, "boots", count));
    ESP_ERROR_CHECK(nvs_commit(nvs));
    nvs_close(nvs);
    ESP_ERROR_CHECK(nvs_open("sea_test", NVS_READONLY, &nvs));
    uint32_t stored;
    ESP_ERROR_CHECK(nvs_get_u32(nvs, "boots", &stored));
    nvs_close(nvs);
    printf("Written=%" PRIu32 " Read=%" PRIu32 " %s\n", count, stored,
        count == stored ? "PASS" : "FAIL");
    puts("Press RESET to confirm persistence");
}
