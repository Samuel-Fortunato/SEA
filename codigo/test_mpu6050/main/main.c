#include <stdio.h>
#include "draw_mpu6050.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mpu6050.h"

/**
 * @brief Teste de leitura do MPU6050 com visualização no terminal
 *
 * Lê o sensor e atualiza o gráfico a cada 100 ms.
 */
void app_main(void)
{
	// Config do bus partilhado, mantem os pinos do teste anterior
	i2c_master_bus_handle_t bus = NULL;
	i2c_master_bus_config_t bus_config = {
		.i2c_port = I2C_NUM_0, .sda_io_num = GPIO_NUM_6, .scl_io_num = GPIO_NUM_7,
		.clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7
	};
	ESP_ERROR_CHECK(mpu6050_init(&bus, &bus_config));

	// Referência de tempo para manter constante o período de atualização
	TickType_t last_wake = xTaskGetTickCount();

	// Esconde o cursor, limpa o ecrã e coloca o cursor no topo
	printf("\033[?25l\033[2J\033[H");
	fflush(stdout);

	while (1) {
		// Adquire uma amostra e apresenta os valores no terminal
		mpu6050_sample_t sample;
		ESP_ERROR_CHECK(mpu6050_read(&sample));
		draw_mpu6050(&sample);
		// Espera até ao próximo instante de amostragem (10 Hz)
		vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(100));
	}
}
