#include "radio.h"
#include "esp_check.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_now.h"
#include "nvs_flash.h"

esp_err_t radio_init(uint8_t channel, wifi_ps_type_t power_save, int8_t tx_power)
{
    ESP_RETURN_ON_FALSE(channel >= 1 && channel <= 14, ESP_ERR_INVALID_ARG, "RADIO",
                        "Invalid WiFi channel %u", (unsigned)channel);

    ESP_RETURN_ON_FALSE(power_save == WIFI_PS_NONE || power_save == WIFI_PS_MIN_MODEM ||
                        power_save == WIFI_PS_MAX_MODEM, ESP_ERR_INVALID_ARG, "RADIO", "Invalid power saving mode");
    ESP_RETURN_ON_FALSE(tx_power == RADIO_TX_POWER_DEFAULT || (tx_power >= 8 && tx_power <= 84),
                        ESP_ERR_INVALID_ARG, "RADIO", "Invalid maximum TX power: %d", (int)tx_power);

    // Inicializa o NVS usado pelo driver WiFi e pela calibração RF
    // WIFI_STORAGE_RAM não desativa o armazenamento de dados de calibração
    ESP_RETURN_ON_ERROR(nvs_flash_init(), "RADIO", "Failed to initialize NVS");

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

    // Configura power saving e o canal antes de iniciar ESP-NOW
    ESP_RETURN_ON_ERROR(esp_wifi_set_ps(power_save), "RADIO", "Failed to set WiFi power saving mode");
    // TX e RX têm de estar no mesmo canal (sem canal secundário)
    ESP_RETURN_ON_ERROR(esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE), "RADIO", "Failed to set WiFi channel %u", (unsigned)channel);

    // A potência máxima só pode ser configurada depois de esp_wifi_start()
    if (tx_power != RADIO_TX_POWER_DEFAULT) {
        ESP_RETURN_ON_ERROR(esp_wifi_set_max_tx_power(tx_power), "RADIO",
                            "Failed to set maximum TX power: %d", (int)tx_power);
    }

    // Inicializa ESP-NOW
    ESP_RETURN_ON_ERROR(esp_now_init(), "RADIO", "Failed to initialize ESP-NOW");
    return ESP_OK;
}
