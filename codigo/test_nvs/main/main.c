#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <inttypes.h>
#include "nvs.h"
#include "nvs_flash.h"

char* separador = "----------//----------";

void app_main(void)
{
	ESP_ERROR_CHECK(nvs_flash_init());

	nvs_handle_t flash_handle;
	ESP_ERROR_CHECK(nvs_open("sea_test", NVS_READWRITE, &flash_handle));

	uint32_t count = 0;

	// Se ainda não foi guardada vai dar erro
	esp_err_t e = nvs_get_u32(flash_handle, "boots", &count);
	// Se o erro não for "key not found" abortar
	if (e != ESP_ERR_NVS_NOT_FOUND) {
		ESP_ERROR_CHECK(e);
	}

	// PRIu32 é uma forma portável de imprimir um int 32 bits
	// (expande para unsigned int ou unsigned long, dependendo da plataforma)
	// Imprime o valor lido
	puts(separador);
	printf("Previous counter: %" PRIu32 "\n", count);
	puts(separador);
	++count;

	// Guarda valor incrementado
	ESP_ERROR_CHECK(nvs_set_u32(flash_handle, "boots", count));

	// Guardar na flash
	ESP_ERROR_CHECK(nvs_commit(flash_handle));

	// Fechar o handle e voltar a abrir
	nvs_close(flash_handle);
	ESP_ERROR_CHECK(nvs_open("sea_test", NVS_READONLY, &flash_handle));

	// Le valor guardado após incrementar
	uint32_t stored;
	ESP_ERROR_CHECK(nvs_get_u32(flash_handle, "boots", &stored));
	nvs_close(flash_handle);

	// Imprime o resumo
	printf("Written = %" PRIu32 "\tRead = %" PRIu32 "\n%s\n", count, stored,
			 count == stored ? "PASS" : "FAIL");
	puts(separador);
	puts("Press RESET to confirm persistence");
}
