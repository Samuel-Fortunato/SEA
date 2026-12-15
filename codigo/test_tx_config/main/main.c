#include <stdio.h>
#include "tx_settings.h"
#include "nvs_flash.h"

// Comparar os campos, não os bytes de padding das structs.
static bool same_config(const tx_settings_t *a, const tx_settings_t *b)
{
	if (a->mode != b->mode)
		return false;

	for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++) {
		if (a->axes[i].min != b->axes[i].min ||
				a->axes[i].center != b->axes[i].center ||
				a->axes[i].max != b->axes[i].max ||
				a->axes[i].dead_zone != b->axes[i].dead_zone ||
				a->axes[i].inverted != b->axes[i].inverted)
			return false;
	}

	for (unsigned i = 0; i < IMU_AXIS_COUNT; i++) {
		if (a->imu[i].max_angle_cdeg != b->imu[i].max_angle_cdeg ||
				a->imu[i].offset_cdeg != b->imu[i].offset_cdeg)
			return false;
	}

	return true;
}

void app_main(void)
{
	ESP_ERROR_CHECK(nvs_flash_init());

	// Des-comentar para apagar flash - RESET
	// nvs_handle_t handle;
	// ESP_ERROR_CHECK(nvs_open("sea_tx_test", NVS_READWRITE, &handle));
	// ESP_ERROR_CHECK(nvs_erase_key(handle, "config_v1"));
	// ESP_ERROR_CHECK(nvs_commit(handle));
	// nvs_close(handle);

	tx_settings_t defaults, config, stored;
	tx_settings_defaults(&defaults);

	puts("\n---------- TX configuration test ----------");

	// No primeiro arranque lê os defaults; após RESET lê os valores guardados.
	ESP_ERROR_CHECK(tx_settings_load(&config));
	printf("Default configuration is valid: %s\n", tx_settings_valid(&defaults) ? "PASS" : "FAIL");

	// Simular uma calibração e uma alteração de modo.
	tx_settings_t example = defaults;
	example.mode = MODE_IMU;
	for (unsigned i = 0; i < JOYSTICK_AXIS_COUNT; i++) {
		example.axes[i].min = 100 + i;
		example.axes[i].center = 2000 + i;
		example.axes[i].max = 3900 - i;
		example.axes[i].dead_zone = 20 + i;
		example.axes[i].inverted = i % 2 != 0;
	}
	example.imu[0].max_angle_cdeg = 3000;
	example.imu[0].offset_cdeg = -1234;
	example.imu[1].max_angle_cdeg = 6000;
	example.imu[1].offset_cdeg = 2345;

	bool boot_defaults = same_config(&config, &defaults);
	bool boot_saved = same_config(&config, &example);
	printf("Configuration loaded at boot: %s\n", boot_saved ? "Saved settings (persistence confirmed)" :
			 boot_defaults ? "Default settings (no saved configuration)" : "Unexpected configuration");

	// Guardar uma vez e voltar a ler da NVS.
	if (!boot_saved)
		ESP_ERROR_CHECK(tx_settings_save(&example));

	ESP_ERROR_CHECK(tx_settings_load(&stored));
	bool readback_ok = same_config(&example, &stored);
	printf("Modified settings saved and read back: %s\n", readback_ok ? "PASS" : "FAIL");

	// Uma configuração inválida não pode substituir a que foi guardada.
	config = example;
	config.axes[0].center = config.axes[0].min;
	bool invalid_rejected = !tx_settings_valid(&config) &&
									tx_settings_save(&config) == ESP_ERR_INVALID_ARG;
	ESP_ERROR_CHECK(tx_settings_load(&stored));
	bool preserved = same_config(&example, &stored);
	printf("Invalid joystick calibration rejected: %s\n", invalid_rejected ? "PASS" : "FAIL");
	printf("Saved settings unchanged after invalid save: %s\n", preserved ? "PASS" : "FAIL");

	puts("\n-------------------------------------------");
	printf("TEST RESULT: %s\n", tx_settings_valid(&defaults) && (boot_defaults || boot_saved) &&
			 readback_ok && invalid_rejected && preserved ? "PASS" : "FAIL");
	if (!boot_saved)
		puts("Press RESET to confirm persistence.");
}
