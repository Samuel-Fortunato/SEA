#include "tx_config.h"
#include "joystick.h"
#include "nvs.h"

// O teste usa outro namespace para não modificar a configuração real do TX.
#ifndef TX_CONFIG_NVS_NAMESPACE
#define TX_CONFIG_NVS_NAMESPACE "sea_tx"
#endif

// A configuração é local à placa. Mudar a versão da chave se a struct mudar.
static const char *const config_key = "config_v1";

void tx_config_defaults(tx_config_t *config)
{
	if (!config)
		return;

	*config = (tx_config_t) { .mode = MODE_JOYSTICK };

	// Calibração inicial dos quatro eixos ADC (12 bits).
	for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++) {
		config->axes[i] = (tx_joystick_axis_config_t) {
			.min = 0,
			.center = 2048,
			.max = JOYSTICK_MAX,
			.dead_zone = 50,
			.inverted = false,
		};
	}

	// Roll e pitch: ângulo máximo de 45 graus, sem offset (centigraus).
	for (unsigned i = 0; i < IMU_AXIS_COUNT; i++) {
		config->imu[i] = (tx_imu_axis_config_t) {
			.max_angle_cdeg = 4500,
			.offset_cdeg = 0,
		};
	}
}

bool tx_config_valid(const tx_config_t *config)
{
	if (!config || (config->mode != MODE_JOYSTICK && config->mode != MODE_IMU))
		return false;

	for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++) {
		const tx_joystick_axis_config_t *axis = &config->axes[i];

		// O centro tem de ficar entre os extremos do ADC.
		if (axis->min >= axis->center || axis->center >= axis->max ||
				axis->max > JOYSTICK_MAX)
			return false;

		// A dead zone não pode ocupar todo o curso de nenhum dos lados.
		if (axis->dead_zone >= axis->center - axis->min ||
				axis->dead_zone >= axis->max - axis->center)
			return false;
	}

	for (unsigned i = 0; i < IMU_AXIS_COUNT; i++) {
		const tx_imu_axis_config_t *axis = &config->imu[i];

		// Limites iniciais: inclinação (0, 90] graus; offset [-180, 180].
		if (axis->max_angle_cdeg == 0 || axis->max_angle_cdeg > 9000 ||
				axis->offset_cdeg < -18000 || axis->offset_cdeg > 18000)
			return false;
	}

	return true;
}

esp_err_t tx_config_load(tx_config_t *config)
{
	if (!config)
		return ESP_ERR_INVALID_ARG;

	nvs_handle_t handle;
	esp_err_t err = nvs_open(TX_CONFIG_NVS_NAMESPACE, NVS_READONLY, &handle);

	// Primeiro arranque: ainda não existe o namespace.
	if (err == ESP_ERR_NVS_NOT_FOUND) {
		tx_config_defaults(config);
		return ESP_OK;
	}
	if (err != ESP_OK)
		return err;

	// Ler para uma variável temporária para não alterar config em caso de erro.
	tx_config_t stored;
	size_t size = sizeof(stored);
	err = nvs_get_blob(handle, config_key, &stored, &size);
	nvs_close(handle);

	if (err == ESP_ERR_NVS_NOT_FOUND) {
		tx_config_defaults(config);
		return ESP_OK;
	}
	if (err == ESP_ERR_NVS_INVALID_LENGTH)
		return ESP_ERR_INVALID_SIZE;
	if (err != ESP_OK)
		return err;
	if (size != sizeof(stored))
		return ESP_ERR_INVALID_SIZE;
	if (!tx_config_valid(&stored))
		return ESP_ERR_INVALID_ARG;

	*config = stored;
	return ESP_OK;
}

esp_err_t tx_config_save(const tx_config_t *config)
{
	if (!tx_config_valid(config))
		return ESP_ERR_INVALID_ARG;

	nvs_handle_t handle;
	esp_err_t err = nvs_open(TX_CONFIG_NVS_NAMESPACE, NVS_READWRITE, &handle);
	if (err != ESP_OK)
		return err;

	// Blob local: não é um pacote do protocolo ESP-NOW.
	err = nvs_set_blob(handle, config_key, config, sizeof(*config));
	if (err == ESP_OK)
		err = nvs_commit(handle);

	nvs_close(handle);
	return err;
}
