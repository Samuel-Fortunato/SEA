#pragma once
#include "control_types.h"
#include "esp_err.h"

// TODO: validate against fixed safe hardware bounds, versioned NVS and defaults.
void rx_settings_defaults(rx_settings_t *config);
bool rx_settings_valid(const rx_settings_t *config);
esp_err_t rx_settings_load(rx_settings_t *config);
esp_err_t rx_settings_save(const rx_settings_t *config);
