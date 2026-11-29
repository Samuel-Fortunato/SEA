#pragma once
#include <stdbool.h>
#include "esp_err.h"
esp_err_t buttons_init(void);
bool buttons_next(int *pin, int *pressed);
