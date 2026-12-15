#include "tx_runtime.h"
#include "joystick.h"
#include "esp_timer.h"

/**
 * @brief Aplica calibração, dead zone e inversão a um eixo filtrado.
 * @param value Leitura ADC filtrada.
 * @param axis Calibração válida do eixo.
 * @return Valor de controlo entre CONTROL_MIN e CONTROL_MAX.
 */
static control_value_t normalize_axis(int value, const tx_joystick_axis_config_t *axis)
{
	int low = axis->center - axis->dead_zone;
	int high = axis->center + axis->dead_zone;
	int32_t result = 0;

	// Saturar nos extremos e mapear cada lado da dead zone separadamente.
	if (value <= axis->min)
		result = CONTROL_MIN;
	else if (value >= axis->max)
		result = CONTROL_MAX;
	else if (value < low)
		result = (int32_t)(value - low) * CONTROL_MAX / (low - axis->min);
	else if (value > high)
		result = (int32_t)(value - high) * CONTROL_MAX / (axis->max - high);

	return axis->inverted ? -result : result;
}

void task_joystick(void *arg)
{
	tx_context_t *ctx = arg;
	TickType_t last_wake = xTaskGetTickCount();

	while (1) {
		int joystick_raw[JOYSTICK_AXIS_COUNT], joystick_filtered[JOYSTICK_AXIS_COUNT];

		// O driver, inicializado no main, faz a média móvel dos quatro eixos.
		if (joystick_read_filtered(joystick_raw, joystick_filtered) == ESP_OK) {
			joystick_sample_t sample;
			sample.timestamp_us = esp_timer_get_time();

			// Copiar a calibração antes de a usar, sem manter o mutex durante I/O.
			tx_joystick_axis_config_t axes[JOYSTICK_AXIS_COUNT];
			xSemaphoreTake(ctx->state_mutex, portMAX_DELAY);
			for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++)
				axes[i] = ctx->state.config.axes[i];
			xSemaphoreGive(ctx->state_mutex);

			// Construir sample
			for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++) {
				sample.raw[i] = joystick_raw[i];
				sample.filtered[i] = joystick_filtered[i];
				sample.normalized[i] = normalize_axis(joystick_filtered[i], &axes[i]);
			}

			// Só interessa a amostra mais recente; a interface e TX usam peek.
			xQueueOverwrite(ctx->adc_queue, &sample);

		} else {
			// Não renovar o timestamp em caso de erro: TX deteta amostras antigas.
			taskENTER_CRITICAL(&ctx->diagnostics_lock);
			ctx->diagnostics.adc_errors++;
			taskEXIT_CRITICAL(&ctx->diagnostics_lock);
		}

		vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(JOYSTICK_PERIOD_MS));
	}
}
