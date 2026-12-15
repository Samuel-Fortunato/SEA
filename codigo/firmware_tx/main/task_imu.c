#include <math.h>
#include "tx_runtime.h"
#include "mpu6050.h"
#include "esp_timer.h"
#include "esp_log.h"

#define RAD_TO_CDEG 5729.57795f

static_assert(IMU_SAMPLES > 0);

/**
 * @brief Converte um ângulo relativo ao centro calibrado num valor de controlo.
 * @param angle_cdeg Ângulo em centigraus, já corrigido pelo offset.
 * @param max_angle_cdeg Inclinação máxima configurada (positiva).
 * @return Valor entre CONTROL_MIN e CONTROL_MAX.
 */
static control_value_t normalize_angle(int32_t angle_cdeg, uint16_t max_angle_cdeg)
{
	if (angle_cdeg >= max_angle_cdeg)
		return CONTROL_MAX;
	if (angle_cdeg <= -(int32_t)max_angle_cdeg)
		return CONTROL_MIN;

	return angle_cdeg * CONTROL_MAX / max_angle_cdeg;
}

void task_imu(void *arg)
{
	tx_context_t *ctx = arg;
	TickType_t last_wake = xTaskGetTickCount();
	esp_err_t last_error = ESP_OK;

	// Média móvel dos três eixos do acelerómetro, antes do cálculo dos ângulos.
	static float history[IMU_SAMPLES][3];
	float sum[3] = {0};
	unsigned head = 0, count = 0;

	while (1) {
		mpu6050_sample_t reading;

		esp_err_t err = mpu6050_read(&reading);
		if (err == ESP_OK) {
			if (last_error != ESP_OK) {
				ESP_LOGI("IMU", "Sampling recovered");
				last_error = ESP_OK;
			}
			imu_sample_t sample;
			sample.timestamp_us = esp_timer_get_time();

			// Referencial da breadboard: X para a frente, Y para a esquerda, Z para cima.
			// Sensor montado com Z positivo para cima; assumir X e Y alinhados.
			const float acceleration[3] = {reading.ax, reading.ay, reading.az};
			if (count < IMU_SAMPLES)
				count++;

			for (unsigned i = 0; i < 3; i++) {
				sum[i] -= history[head][i];
				history[head][i] = acceleration[i];
				sum[i] += acceleration[i];
			}
			head = (head + 1) % IMU_SAMPLES;

			float ax = sum[0] / count;
			float ay = sum[1] / count;
			float az = sum[2] / count;

			// Inclinação pelo acelerómetro, válida sobretudo em repouso.
			sample.roll_cdeg = (int16_t)lroundf(atan2f(ay, az) * RAD_TO_CDEG);
			sample.pitch_cdeg = (int16_t)lroundf(atan2f(-ax, hypotf(ay, az)) * RAD_TO_CDEG);

			// Copiar a calibração sem manter o mutex durante a leitura I2C.
			tx_imu_axis_config_t roll_config, pitch_config;
			xSemaphoreTake(ctx->state_mutex, portMAX_DELAY);
			roll_config = ctx->state.config.imu[0];
			pitch_config = ctx->state.config.imu[1];
			xSemaphoreGive(ctx->state_mutex);

			// O offset representa o ângulo medido na posição neutra.
			int32_t roll = (int32_t)sample.roll_cdeg - roll_config.offset_cdeg;
			int32_t pitch = (int32_t)sample.pitch_cdeg - pitch_config.offset_cdeg;

			// Roll é circular: corrigir a passagem entre -180 e +180 graus.
			if (roll > 18000)
				roll -= 36000;
			else if (roll < -18000)
				roll += 36000;

			sample.roll = normalize_angle(roll, roll_config.max_angle_cdeg);
			sample.pitch = normalize_angle(pitch, pitch_config.max_angle_cdeg);

			xQueueOverwrite(ctx->imu_queue, &sample);
		} else {
			// Preservar a última amostra válida e o respetivo timestamp.
			taskENTER_CRITICAL(&ctx->diagnostics_lock);
			ctx->diagnostics.imu_errors++;
			taskEXIT_CRITICAL(&ctx->diagnostics_lock);
			if (err != last_error)
				ESP_LOGW("IMU", "Sampling failed: %s", esp_err_to_name(err));
			last_error = err;
			// Não tentar recuperar períodos perdidos durante uma falha de I/O.
			vTaskDelay(pdMS_TO_TICKS(INPUT_RETRY_MS));
			last_wake = xTaskGetTickCount();
			continue;
		}

		if (xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(IMU_PERIOD_MS)) == pdFALSE) {
			vTaskDelay(1);
			last_wake = xTaskGetTickCount();
		}
	}
}
