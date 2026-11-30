#pragma once
#include "esp_err.h"

/**
 * @brief Inicializa o WiFi em modo Station, no canal 1, e o ESP-NOW.
 *
 * @return ESP_OK em caso de sucesso ou o erro da inicialização.
 */
esp_err_t radio_init(void);
