#include "esp_log.h"
#include "nvs_flash.h"
#include "joystick.h"
#include "mpu6050.h"
#include "lcd.h"
#include "tx_shared.h"
#include "tx_pinout.h"

// O contexto e o bus existem durante toda a execução do firmware.
static tx_context_t ctx = {
	.diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};
static i2c_master_bus_handle_t i2c_bus;

/**
 * @brief Cria os recursos partilhados antes de arrancar as tasks.
 */
static void init_resources(void)
{
	ctx.state_mutex = xSemaphoreCreateMutex();
	ctx.adc_queue = xQueueCreate(TX_ADC_QUEUE_LEN, sizeof(joystick_sample_t));
	ctx.imu_queue = xQueueCreate(TX_IMU_QUEUE_LEN, sizeof(imu_sample_t));
	ctx.button_queue = xQueueCreate(TX_BUTTON_QUEUE_LEN, sizeof(button_id_t));
	ctx.remote_request_queue = xQueueCreate(TX_REQUEST_QUEUE_LEN, sizeof(remote_request_t));
	ctx.espnow_reply_queue = xQueueCreate(TX_REPLY_QUEUE_LEN, sizeof(tx_reply_t));
	ctx.remote_result_queue = xQueueCreate(TX_RESULT_QUEUE_LEN, sizeof(remote_result_t));

	ESP_ERROR_CHECK(ctx.state_mutex && ctx.adc_queue && ctx.imu_queue &&
					ctx.button_queue && ctx.remote_request_queue &&
					ctx.espnow_reply_queue && ctx.remote_result_queue
					? ESP_OK : ESP_ERR_NO_MEM);
}

/**
 * @brief Inicializa os joysticks, o MPU6050 e o LCD.
 */
static void init_peripherals(void)
{
	const adc_channel_t channels[] = { TX_J1_X, TX_J1_Y, TX_J2_X, TX_J2_Y };
	ESP_ERROR_CHECK(joystick_init(channels, JOYSTICK_AXIS_COUNT, 10));

	// MPU6050 e LCD usam o mesmo bus I2C, com pull-ups externos.
	const i2c_master_bus_config_t bus_config = {
		.i2c_port = I2C_NUM_0,
		.sda_io_num = TX_I2C_SDA,
		.scl_io_num = TX_I2C_SCL,
		.clk_source = I2C_CLK_SRC_DEFAULT,
		.glitch_ignore_cnt = 7,
	};
	ESP_ERROR_CHECK(mpu6050_init(&i2c_bus, &bus_config));
	lcd_config_t lcd_config = lcd_default_config();
	ESP_ERROR_CHECK(lcd_init(&i2c_bus, NULL, &lcd_config));
	ESP_ERROR_CHECK(lcd_line(0, "SEA - TX"));
	ESP_ERROR_CHECK(lcd_line(1, "Initializing tasks"));
}

/**
 * @brief Inicializa o firmware TX e arranca as tasks implementadas.
 */
void app_main(void)
{
	ESP_ERROR_CHECK(nvs_flash_init());
	ESP_ERROR_CHECK(tx_config_load(&ctx.state.config));
	init_resources();
	init_peripherals();

	ESP_ERROR_CHECK(xTaskCreate(task_joystick, "joysticks", TX_JOYSTICK_STACK_BYTES,
							   &ctx, TX_JOYSTICK_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
	ESP_ERROR_CHECK(xTaskCreate(task_imu, "imu", TX_IMU_STACK_BYTES,
							   &ctx, TX_IMU_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	// A task dos botões inicializa os seus próprios GPIO.
	ESP_ERROR_CHECK(xTaskCreate(task_buttons, "buttons", TX_BUTTON_STACK_BYTES,
							   &ctx, TX_BUTTON_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
	ESP_ERROR_CHECK(xTaskCreate(task_diagnostics, "diagnostics", TX_DIAGNOSTICS_STACK_BYTES,
							   &ctx, TX_DIAGNOSTICS_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	// TODO: inicializar radio/peer/callbacks e arrancar transmissão e interface.
	ESP_LOGI("FIRMWARE_TX", "Local peripherals started; transmission and menu pending");
	ESP_ERROR_CHECK(lcd_line(1, "Local inputs ready"));
	ESP_ERROR_CHECK(lcd_line(2, "ESP-NOW/menu pending"));
}
