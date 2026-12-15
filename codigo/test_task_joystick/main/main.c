#include <stdio.h>
#include "tx_runtime.h"
#include "tx_pinout.h"
#include "joystick.h"
#include "esp_timer.h"

static tx_context_t ctx = {
	.diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};

/**
 * @brief Testa a task dos joysticks isoladamente, lendo as amostras da queue ADC.
 */
void app_main(void)
{
	const adc_channel_t channels[] = { TX_J1_X, TX_J1_Y, TX_J2_X, TX_J2_Y };
	ESP_ERROR_CHECK(joystick_init(channels, JOYSTICK_AXIS_COUNT, 10));

	// Calibração de teste; ajustar se os extremos físicos forem diferentes.
	for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++) {
		ctx.state.config.axes[i] = (tx_joystick_axis_config_t) {
			.min = 0, .center = 2048, .max = JOYSTICK_MAX, .dead_zone = 50,
		};
	}
	// Inverter J2 Y para testar também a inversão de um eixo.
	ctx.state.config.axes[3].inverted = true;

	ctx.state_mutex = xSemaphoreCreateMutex();
	ctx.adc_queue = xQueueCreate(TX_ADC_QUEUE_LEN, sizeof(joystick_sample_t));
	ESP_ERROR_CHECK(ctx.state_mutex && ctx.adc_queue ? ESP_OK : ESP_ERR_NO_MEM);
	ESP_ERROR_CHECK(xTaskCreate(task_joystick, "joysticks", TX_JOYSTICK_STACK_BYTES,
							   &ctx, TX_JOYSTICK_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	puts("\n--- Joystick task test ---");
	printf("Centre = 0; calibrated extremes = %ld / +%ld. J2 Y inverted.\n",
		   (long)CONTROL_MIN, (long)CONTROL_MAX);
	puts("Raw / filtered / normalized | sample age");

	while (1) {
		joystick_sample_t sample;
		if (xQueuePeek(ctx.adc_queue, &sample, pdMS_TO_TICKS(1000)) == pdTRUE) {
			printf("J1 X %4u/%4u/%+6d | Y %4u/%4u/%+6d\n",
				   (unsigned)sample.raw[0], (unsigned)sample.filtered[0], (int)sample.normalized[0],
				   (unsigned)sample.raw[1], (unsigned)sample.filtered[1], (int)sample.normalized[1]);
			printf("J2 X %4u/%4u/%+6d | Y %4u/%4u/%+6d | age %lld ms\n",
				   (unsigned)sample.raw[2], (unsigned)sample.filtered[2], (int)sample.normalized[2],
				   (unsigned)sample.raw[3], (unsigned)sample.filtered[3], (int)sample.normalized[3],
				   (long long)((esp_timer_get_time() - sample.timestamp_us) / 1000));
		} else {
			puts("No ADC sample received");
		}
		vTaskDelay(pdMS_TO_TICKS(500));
	}
}
