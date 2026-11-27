#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include "esp_now.h"
#include "freertos/queue.h"
#include "radio.h"

typedef struct { uint8_t mac[6]; uint32_t seq; int rssi; } packet_t;
static QueueHandle_t queue;
static void received(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (!info || len != sizeof(uint32_t)) return;
    packet_t p = {0};
    memcpy(p.mac, info->src_addr, 6);
    memcpy(&p.seq, data, sizeof(p.seq));
    p.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
    xQueueSend(queue, &p, 0);
}
void app_main(void)
{
    queue = xQueueCreate(10, sizeof(packet_t));
    if (!queue) ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(radio_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(received));
    puts("RX waiting on channel 1");
    uint32_t count = 0;
    while (1) {
        packet_t p;
        if (xQueueReceive(queue, &p, pdMS_TO_TICKS(3000))) {
            printf("RX seq=%" PRIu32 " count=%" PRIu32 " RSSI=%d dBm from %02x:%02x:%02x:%02x:%02x:%02x\n",
                p.seq, ++count, p.rssi, p.mac[0], p.mac[1], p.mac[2], p.mac[3], p.mac[4], p.mac[5]);
        } else puts("No packets received in 3 s");
    }
}
