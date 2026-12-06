#pragma once
#include "control_types.h"
#include "esp_err.h"

// TODO: validate against fixed safe hardware bounds, versioned NVS and defaults.
void rx_config_defaults(rx_config_t *config);
bool rx_config_valid(const rx_config_t *config);
esp_err_t rx_config_load(rx_config_t *config);
esp_err_t rx_config_save(const rx_config_t *config);
