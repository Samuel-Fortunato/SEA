#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include "esp_now.h"
#include "radio.h"

void app_main(void)
{
    ESP_ERROR_CHECK(radio_init());
    esp_now_peer_info_t peer = {
        .peer_addr = {255,255,255,255,255,255}, .channel = 1,
        .ifidx = WIFI_IF_STA, .encrypt = false
    };
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));
    for (uint32_t seq = 0; ; seq++) {
        esp_err_t e = esp_now_send(peer.peer_addr, (uint8_t *)&seq, sizeof(seq));
        printf("TX sequence=%" PRIu32 " enqueue=%s\n", seq, esp_err_to_name(e));
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
