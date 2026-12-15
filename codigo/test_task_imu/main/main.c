#include <stdio.h>
#include "tx_runtime.h"
#include "tx_pinout.h"
#include "mpu6050.h"
#include "esp_timer.h"

static tx_context_t ctx = {
	.diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};

/**
 * @brief Testa a task do IMU isoladamente, lendo as amostras da queue IMU.
 */
void app_main(void)
{
	i2c_master_bus_handle_t bus = NULL;
	i2c_master_bus_config_t bus_config = {
		.i2c_port = I2C_NUM_0,
		.sda_io_num = TX_I2C_SDA,
		.scl_io_num = TX_I2C_SCL,
		.clk_source = I2C_CLK_SRC_DEFAULT,
		.glitch_ignore_cnt = 7,
	};
	ESP_ERROR_CHECK(mpu6050_init(&bus, &bus_config));

	// Calibração de teste: 45 graus de curso em cada sentido.
	// Offset de +10 graus no roll para verificar a correção da posição neutra.
	ctx.state.config.imu[0] = (tx_imu_axis_config_t) {
		.max_angle_cdeg = 4500, .offset_cdeg = 1000,
	};
	ctx.state.config.imu[1] = (tx_imu_axis_config_t) {
		.max_angle_cdeg = 4500, .offset_cdeg = 0,
	};

	ctx.state_mutex = xSemaphoreCreateMutex();
	ctx.imu_queue = xQueueCreate(TX_IMU_QUEUE_LEN, sizeof(imu_sample_t));
	ESP_ERROR_CHECK(ctx.state_mutex && ctx.imu_queue ? ESP_OK : ESP_ERR_NO_MEM);
	ESP_ERROR_CHECK(xTaskCreate(task_imu, "imu", TX_IMU_STACK_BYTES,
							   &ctx, TX_IMU_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	puts("\n--- IMU task test ---");
	puts("Neutral: roll +10 deg, pitch 0 deg. Full control at +/-45 deg from neutral.");
	puts("Measured angle (deg) / normalized | sample age");

	while (1) {
		imu_sample_t sample;
		if (xQueuePeek(ctx.imu_queue, &sample, pdMS_TO_TICKS(1000)) == pdTRUE) {
			printf("Roll %+7.2f/%+6d | Pitch %+7.2f/%+6d | age %lld ms\n",
				   sample.roll_cdeg / 100.0, (int)sample.roll,
				   sample.pitch_cdeg / 100.0, (int)sample.pitch,
				   (long long)((esp_timer_get_time() - sample.timestamp_us) / 1000));
		} else {
			puts("No IMU sample received");
		}
		vTaskDelay(pdMS_TO_TICKS(100));
	}
}
