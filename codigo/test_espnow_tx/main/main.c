#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <inttypes.h>
#include "esp_now.h"
#include "radio.h"

void app_main(void)
{
	const uint8_t wifi_channel = 1;
	ESP_ERROR_CHECK(radio_init(wifi_channel, WIFI_PS_NONE, RADIO_TX_POWER_DEFAULT));

	// Config do peer em broadcast (FF:FF:FF:FF:FF:FF) no canal atual do radio
	// Não precisamos de saber o MAC do RX. Sem encriptação neste teste
	esp_now_peer_info_t peer = {
		.peer_addr = {255,255,255,255,255,255},
		.channel = 0, // Usa o canal configurado em radio_init()
		.ifidx = WIFI_IF_STA,
		.encrypt = false
	};
	// Regista o destinatário antes de enviar
	ESP_ERROR_CHECK(esp_now_add_peer(&peer));

	for (uint32_t seq = 0; ; seq++) {
		// Envia os 4 bytes do contador, cast para ponteiro de bytes
		esp_err_t e = esp_now_send(
							  peer.peer_addr,
							  (const uint8_t *)&seq,
							  sizeof(seq)
						  );
		// ESP_OK indica que o pedido de envio foi aceite, não que o RX recebeu
		printf("TX sequence=%" PRIu32 " request sent=%s\n", seq, esp_err_to_name(e));
		// Envia um pacote aproximadamente a cada segundo
		vTaskDelay(pdMS_TO_TICKS(1000));
	}
}
