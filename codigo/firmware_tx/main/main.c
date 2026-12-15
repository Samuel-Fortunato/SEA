#include "esp_log.h"
#include <string.h>
#include "esp_now.h"
#include "esp_wifi.h"
#include "radio.h"
#include "joystick.h"
#include "mpu6050.h"
#include "lcd.h"
#include "tx_runtime.h"
#include "tx_pinout.h"

// O contexto e o bus existem durante toda a execução do firmware.
static tx_context_t ctx = {
	.diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};
static i2c_master_bus_handle_t i2c_bus;

// Preencher com o MAC Station do RX antes dos testes de comunicação.
static const uint8_t rx_mac[6] = {
	0x48, 0xF6, 0xEE, 0xD3, 0xE8, 0xE4
};

/**
 * @brief Notifica a task de transmissão quando termina um envio ESP-NOW.
 */
static void send_callback(const esp_now_send_info_t *info, esp_now_send_status_t status)
{
	if (info && info->des_addr && ctx.transmission_task &&
			memcmp(info->des_addr, ctx.peer_mac, sizeof(ctx.peer_mac)) == 0)
		xTaskNotify(ctx.transmission_task, status, eSetValueWithOverwrite);
}

/**
 * @brief Copia respostas do RX para a queue sem bloquear a task WiFi.
 */
static void receive_callback(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
	if (!info || !info->src_addr || !data ||
			len < PROTOCOL_HEADER_SIZE || len > PROTOCOL_MAX_SIZE ||
			memcmp(info->src_addr, ctx.peer_mac, sizeof(ctx.peer_mac)) != 0)
		return;

	tx_reply_t reply = {
		.length = len,
		.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0,
	};
	memcpy(reply.mac, info->src_addr, sizeof(reply.mac));
	memcpy(reply.bytes, data, len);

	if (xQueueSend(ctx.espnow_reply_queue, &reply, 0) != pdTRUE) {
		taskENTER_CRITICAL(&ctx.diagnostics_lock);
		ctx.diagnostics.reply_drops++;
		taskEXIT_CRITICAL(&ctx.diagnostics_lock);
	}
}

/**
 * @brief Regista o RX e os callbacks, com as queues já inicializadas.
 * @return true se o MAC do RX estiver configurado e o peer estiver pronto.
 */
static bool init_peer(void)
{
	uint8_t mac[6];
	ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA, mac));
	ESP_LOGI("FIRMWARE_TX", "TX station MAC: %02X:%02X:%02X:%02X:%02X:%02X",
				mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

	const uint8_t unset_mac[6] = {0};
	if (memcmp(rx_mac, unset_mac, sizeof(rx_mac)) == 0) {
		ESP_LOGW("FIRMWARE_TX", "RX MAC not configured; transmission disabled");
		return false;
	}
	// O protocolo utiliza unicast; rejeitar endereços de grupo/broadcast.
	ESP_ERROR_CHECK((rx_mac[0] & 1) == 0 ? ESP_OK : ESP_ERR_INVALID_ARG);
	memcpy(ctx.peer_mac, rx_mac, sizeof(ctx.peer_mac));

	esp_now_peer_info_t peer = {
		.channel = 0, // Canal configurado em radio_init().
		.ifidx = WIFI_IF_STA,
		.encrypt = false,
	};
	memcpy(peer.peer_addr, ctx.peer_mac, sizeof(peer.peer_addr));
	ESP_ERROR_CHECK(esp_now_add_peer(&peer));
	ESP_ERROR_CHECK(esp_now_register_send_cb(send_callback));
	ESP_ERROR_CHECK(esp_now_register_recv_cb(receive_callback));
	return true;
}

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

/** Regista uma falha de arranque sem gerar um panic. */
static bool init_ok(esp_err_t err, const char *description)
{
	if (err == ESP_OK)
		return true;
	ESP_LOGE("FIRMWARE_TX", "%s: %s", description, esp_err_to_name(err));
	ESP_LOGE("FIRMWARE_TX", "TX not started. Fix the problem and reset.");
	return false;
}

/**
 * @brief Inicializa os joysticks, o MPU6050 e o LCD.
 */
static bool init_peripherals(void)
{
	const adc_channel_t channels[] = { TX_J1_X, TX_J1_Y, TX_J2_X, TX_J2_Y };
	if (!init_ok(joystick_init(channels, JOYSTICK_AXIS_COUNT, JOYSTICK_SAMPLES),
	             "Joystick ADC initialization failed"))
		return false;

	// MPU6050 e LCD usam o mesmo bus I2C, com pull-ups externos.
	const i2c_master_bus_config_t bus_config = {
		.i2c_port = I2C_NUM_0,
		.sda_io_num = TX_I2C_SDA,
		.scl_io_num = TX_I2C_SCL,
		.clk_source = I2C_CLK_SRC_DEFAULT,
		.glitch_ignore_cnt = 7,
	};
	esp_err_t err = mpu6050_init(&i2c_bus, &bus_config);
	if (err != ESP_OK) {
		ESP_LOGE("FIRMWARE_TX", "Check MPU6050 power, GND, SDA GPIO%d and SCL GPIO%d",
		         TX_I2C_SDA, TX_I2C_SCL);
		return init_ok(err, "MPU6050 initialization failed");
	}

	lcd_config_t lcd_config = lcd_default_config();
	err = lcd_init(&i2c_bus, NULL, &lcd_config);
	if (err != ESP_OK) {
		ESP_LOGE("FIRMWARE_TX", "Check LCD power, GND, SDA GPIO%d and SCL GPIO%d",
		         TX_I2C_SDA, TX_I2C_SCL);
		return init_ok(err, "LCD initialization failed");
	}
	return init_ok(lcd_line(0, "SEA - TX"), "LCD startup write failed") &&
	       init_ok(lcd_line(1, "Initializing tasks"), "LCD startup write failed");
}

/**
 * @brief Inicializa o firmware TX e arranca as tasks implementadas.
 */
void app_main(void)
{
	// radio_init também inicializa NVS; não apagar a flash em caso de erro.
	if (!init_ok(radio_init(1, WIFI_PS_NONE, RADIO_TX_POWER_DEFAULT),
	             "Radio/NVS initialization failed") ||
	    !init_ok(tx_settings_load(&ctx.state.config), "Could not load TX settings"))
		return;
	init_resources();
	if (!init_peripherals())
		return;
	ctx.diagnostics.lcd_online = true;
	bool peer_ready = init_peer();

	ESP_ERROR_CHECK(xTaskCreate(task_joystick, "joysticks", TX_JOYSTICK_STACK_BYTES,
										 &ctx, TX_JOYSTICK_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
	ESP_ERROR_CHECK(xTaskCreate(task_imu, "imu", TX_IMU_STACK_BYTES,
										 &ctx, TX_IMU_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	// A task dos botões inicializa os seus próprios GPIO.
	ESP_ERROR_CHECK(xTaskCreate(task_buttons, "buttons", TX_BUTTON_STACK_BYTES,
										 &ctx, TX_BUTTON_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
	ESP_ERROR_CHECK(xTaskCreate(task_diagnostics, "diagnostics", TX_DIAGNOSTICS_STACK_BYTES,
										 &ctx, TX_DIAGNOSTICS_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	if (peer_ready)
		ESP_ERROR_CHECK(xTaskCreate(task_transmission, "transmission", TX_TRANSMISSION_STACK_BYTES,
											 &ctx, TX_TRANSMISSION_PRIORITY, &ctx.transmission_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	// A partir daqui, apenas a task_interface escreve no LCD.
	ESP_ERROR_CHECK(xTaskCreate(task_interface, "interface", TX_INTERFACE_STACK_BYTES,
							   &ctx, TX_INTERFACE_PRIORITY, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);

	ESP_LOGI("FIRMWARE_TX", "TX tasks started");
}
