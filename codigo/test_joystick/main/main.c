#include <stdio.h>
#include "draw_joysticks.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "joystick.h"

/*
 * ADC-CH0 - PIN 0 - Joystick A xx - preto
 * ADC-CH1 - PIN 1 - Joystick A yy - amarelo
 * ADC-CH2 - PIN 2 - Joystick B xx
 * ADC-CH2 - PIN 2 - Joystick B yy
 * */

void app_main(void)
{
	printf("\033[2J\033[H\033[?25l");

	ESP_ERROR_CHECK(joystick_init());
	while (1) {
		int a[4];
		ESP_ERROR_CHECK(joystick_read(a));
		draw_joysticks(a);
		vTaskDelay(pdMS_TO_TICKS(50));
	}

	printf("\033[?25h");
}
