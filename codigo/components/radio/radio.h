#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "esp_wifi_types.h"

#define RADIO_TX_POWER_DEFAULT 0 /**< Mantém a potência definida pelo ESP-IDF */

/**
 * @brief Inicializa o WiFi em modo Station, no canal selecionado, e o ESP-NOW.
 *
 * @param channel Canal WiFi primário (1-14, sujeito à configuração regional do WiFi)
 * @param power_save Modo de power saving (WIFI_PS_NONE, WIFI_PS_MIN_MODEM ou WIFI_PS_MAX_MODEM)
 * @param tx_power Potência máxima em unidades de 0.25 dBm (8 a 84), ou RADIO_TX_POWER_DEFAULT
 * @note O limite real depende do hardware, PHY, canal e configuração regional.
 * @return ESP_OK em caso de sucesso ou o erro da inicialização.
 */
esp_err_t radio_init(uint8_t channel, wifi_ps_type_t power_save, int8_t tx_power);
