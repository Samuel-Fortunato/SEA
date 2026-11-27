#pragma once
#include "esp_err.h"
esp_err_t joystick_init(void);
esp_err_t joystick_read(int values[4]);
