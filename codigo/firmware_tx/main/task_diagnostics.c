#include <stdio.h>
#include "tx_runtime.h"
#include "esp_timer.h"

void task_diagnostics(void *arg)
{
	tx_context_t *ctx = arg;
	TickType_t last_wake = xTaskGetTickCount();

	while (1) {
		joystick_sample_t adc;
		imu_sample_t imu;

		// Ler as amostras sem as retirar das queues.
		bool adc_ready = xQueuePeek(ctx->adc_queue, &adc, 0) == pdTRUE;
		bool imu_ready = xQueuePeek(ctx->imu_queue, &imu, 0) == pdTRUE;

		// Copiar os contadores numa secção crítica curta.
		tx_diagnostics_t diag;
		taskENTER_CRITICAL(&ctx->diagnostics_lock);
		diag = ctx->diagnostics;
		taskEXIT_CRITICAL(&ctx->diagnostics_lock);

		int64_t now = esp_timer_get_time();
		if (adc_ready)
			printf("Joysticks: %6d %6d %6d %6d | age %lld ms\n",
				   (int)adc.normalized[0], (int)adc.normalized[1],
				   (int)adc.normalized[2], (int)adc.normalized[3],
				   (long long)((now - adc.timestamp_us) / 1000));
		else
			puts("Joysticks: waiting for sample");

		if (imu_ready)
			printf("IMU: roll %+.2f / %+6d | pitch %+.2f / %+6d | age %lld ms\n",
				   imu.roll_cdeg / 100.0, (int)imu.roll,
				   imu.pitch_cdeg / 100.0, (int)imu.pitch,
				   (long long)((now - imu.timestamp_us) / 1000));
		else
			puts("IMU: waiting for sample");

		printf("Buttons pending: %u | Errors: ADC=%lu IMU=%lu | Button drops=%lu\n",
			   (unsigned)uxQueueMessagesWaiting(ctx->button_queue),
			   (unsigned long)diag.adc_errors, (unsigned long)diag.imu_errors,
			   (unsigned long)diag.button_drops);

		printf("TX: CONTROL sent=%lu | Send errors=%lu | Reply drops=%lu | CONFIG timeouts=%lu",
			   (unsigned long)diag.control_sent, (unsigned long)diag.send_errors,
			   (unsigned long)diag.reply_drops, (unsigned long)diag.config_timeouts);
		if (diag.control_sent)
			printf(" | Last CONTROL %lld ms ago", (long long)((now - diag.last_control_us) / 1000));
		if (diag.last_rssi)
			printf(" | RX RSSI %d dBm", (int)diag.last_rssi);
		printf("\n\n");

		vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(DIAGNOSTICS_PERIOD_MS));
	}
}
