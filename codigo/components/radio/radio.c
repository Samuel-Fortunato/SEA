#include "radio.h"
#include "esp_check.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_now.h"
#include "nvs_flash.h"

esp_err_t radio_init(void)
{
    // Do not erase existing NVS automatically.
    ESP_RETURN_ON_ERROR(nvs_flash_init(), "RADIO", "NVS");
    ESP_RETURN_ON_ERROR(esp_netif_init(), "RADIO", "netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), "RADIO", "event loop");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), "RADIO", "WiFi");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), "RADIO", "storage");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), "RADIO", "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), "RADIO", "start");
    ESP_RETURN_ON_ERROR(esp_wifi_set_ps(WIFI_PS_NONE), "RADIO", "power save");
    ESP_RETURN_ON_ERROR(esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE), "RADIO", "channel");
    return esp_now_init();
}
