#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include "draw_joysticks.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "joystick.h"

// Config dos canais ADC1; o numero de eixos vem do tamanho desta array
// Ordem: J1 X, J1 Y, J2 X, J2 Y (como em firmware_tx/main/tx_pinout.h)
static const adc_channel_t adc_channels[] = {
	ADC_CHANNEL_1, ADC_CHANNEL_0, ADC_CHANNEL_3, ADC_CHANNEL_2
};
#define AXIS_COUNT (sizeof(adc_channels) / sizeof(adc_channels[0]))

// estrutura que representa uma leitura - contem X elementos, numero de eixos de joystick - contem input raw e filtrado por media movel
typedef struct {
	int raw[AXIS_COUNT];
	int filtered[AXIS_COUNT];
} joystick_sample_t;

static QueueHandle_t queue_amostras;

/**
 * @brief Task que le os valres filtrados (por média movel) dos eixos dos joysticks
 *
 * Samples the joystick axes every 10 ms. Stores the raw and filtered readings in the sample queue (queue size 1), overwrites previos sample.
 *
 * @param arg Unused task parameter
 */
static void task_read_sample(void *arg)
{
	TickType_t last_wake = xTaskGetTickCount();
	joystick_sample_t sample;
	while (1) {
		ESP_ERROR_CHECK(joystick_read_filtered(sample.raw, sample.filtered));
		xQueueOverwrite(queue_amostras, &sample);
		vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(10));
	}
}

void app_main(void)
{
	ESP_ERROR_CHECK(joystick_init(adc_channels, AXIS_COUNT, 10));

	joystick_calibration_t cal[AXIS_COUNT];
	for (int i = 0; i < AXIS_COUNT; i++) {
		joystick_calibration_reset(&cal[i]);
	}

	// Read individual keys without blocking the display refresh.
	int flags = fcntl(STDIN_FILENO, F_GETFL);
	ESP_ERROR_CHECK(flags < 0 ||
						 fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK) < 0
						 ? ESP_FAIL : ESP_OK);

	// Queue de leituras com tamanho 1 - só interessa a leitura mais recente
	queue_amostras = xQueueCreate(1, sizeof(joystick_sample_t));
	ESP_ERROR_CHECK(queue_amostras == NULL ? ESP_ERR_NO_MEM : ESP_OK);
	ESP_ERROR_CHECK(xTaskCreate(task_read_sample, "joystick_adc_task", 3072, NULL, 5, NULL)
						 == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	unsigned selected = 0;
	TickType_t display_last_wake = xTaskGetTickCount();

	printf("\033[2J\033[H\033[?25l");
	while (1) {
		char key;
		// Bound the number of characters per frame.
		for (int n = 0; n < 32 && read(STDIN_FILENO, &key, 1) == 1; n++) {
			switch (key) {
			case '8':
				selected = (selected + AXIS_COUNT - 1) % AXIS_COUNT;
				break;
			case '2':
				selected = (selected + 1) % AXIS_COUNT;
				break;
			case '5':
				joystick_calibration_reset(&cal[selected]);
				break;
			default:
				joystick_calibration_adjust(&cal[selected], key);
				break;
			}
		}

		joystick_sample_t sample;
		int values[AXIS_COUNT];
		if (xQueuePeek(queue_amostras, &sample, portMAX_DELAY) == pdTRUE) {
			for (int i = 0; i < AXIS_COUNT; i++)
				values[i] = joystick_calibration_apply(sample.filtered[i], &cal[i]);

			draw_joysticks(values, sample.filtered, cal, AXIS_COUNT, selected);
		}
		vTaskDelayUntil(&display_last_wake, pdMS_TO_TICKS(100));
	}
}





















