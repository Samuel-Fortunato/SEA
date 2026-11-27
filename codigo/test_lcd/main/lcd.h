#pragma once
#include "esp_err.h"
esp_err_t lcd_init(void);
esp_err_t lcd_line(unsigned row, const char *text);
