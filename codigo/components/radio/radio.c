#include "radio.h"
#include "esp_check.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_now.h"
#include "nvs_flash.h"

esp_err_t radio_init(void)
{
    // Inicializa o NVS utilizado pelo driver WiFi, sem apagar dados existentes
    ESP_RETURN_ON_ERROR(nvs_flash_init(), "RADIO", "Failed to initialize NVS");

    // Inicializa a infraestrutura de rede do ESP-IDF
    ESP_RETURN_ON_ERROR(esp_netif_init(), "RADIO", "Failed to initialize ESP-NETIF");
    // Cria o event loop para os eventos do sistema (WiFi, etc.)
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), "RADIO", "Failed to create default event loop");

    // Config default e inicialização do driver WiFi
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), "RADIO", "Failed to initialize WiFi driver");

    // Guarda a config do WiFi apenas na RAM, não no NVS
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), "RADIO", "Failed to set WiFi configuration storage to RAM");
    // Usa a interface Station, sem criar um AP nem se ligar a uma rede
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), "RADIO", "Failed to set WiFi mode to Station");
    // Liga o WiFi antes de configurar o canal e inicializar ESP-NOW
    ESP_RETURN_ON_ERROR(esp_wifi_start(), "RADIO", "Failed to start WiFi");

    // Desativa power saving para manter o rádio disponível
    ESP_RETURN_ON_ERROR(esp_wifi_set_ps(WIFI_PS_NONE), "RADIO", "Failed to disable WiFi power saving");
    // TX e RX têm de estar no mesmo canal (1, sem canal secundário)
    ESP_RETURN_ON_ERROR(esp_wifi_set_channel(1, WIFI_SECOND_CHAN_NONE), "RADIO", "Failed to set WiFi channel 1");

    // Inicializa ESP-NOW
    ESP_RETURN_ON_ERROR(esp_now_init(), "RADIO", "Failed to initialize ESP-NOW");
    return ESP_OK;
}
