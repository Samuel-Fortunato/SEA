#include <stdio.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include "esp_now.h"
#include "freertos/queue.h"
#include "radio.h"

// Info guardada na queue: MAC do TX, contador recebido e RSSI em dBm
// Apenas o contador é enviado pelo TX, o resto vem do driver WiFi
typedef struct {
	uint8_t mac[6];
	uint32_t seq;
	int rssi;
} my_packet_t;
static QueueHandle_t queue;

/**
 * @brief Callback chamado pelo driver WiFi quando chega um pacote ESP-NOW
 *
 * @param info Info da receção (MAC do TX e metadados do rádio)
 * @param data Ponteiro para os bytes recebidos
 * @param len Numero de bytes recebidos
 * @note Corre na task do WiFi, não deve bloquear
 */
static void received_callback(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
	// Ignora pacotes sem info de receção ou que não tenham os 4 bytes esperados
	if (!info || len != sizeof(uint32_t)) return;

	my_packet_t pacote = {0};
	// Copia a info e os dados porque os ponteiros são válidos durante o callback
	memcpy(pacote.mac, info->src_addr, 6);
	memcpy(&pacote.seq, data, sizeof(pacote.seq));
	// Intensidade do sinal recebido, 0 se não houver info do rádio
	pacote.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;

	// Passa o pacote para o main processar, sem bloquear a task do WiFi
	// Se a queue estiver cheia, perde-se o pacote
	xQueueSend(queue, &pacote, 0);
}
void app_main(void)
{
	// Queue para 10 pacotes, criada antes de registar o callback
	queue = xQueueCreate(10, sizeof(my_packet_t));
	if (!queue) ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
	const uint8_t wifi_channel = 1;
	ESP_ERROR_CHECK(radio_init(wifi_channel, WIFI_PS_NONE, RADIO_TX_POWER_DEFAULT));
	// Regista a função que vai ser chamada sempre que chegar um pacote
	ESP_ERROR_CHECK(esp_now_register_recv_cb(received_callback));
	printf("RX waiting on channel %u\n", (unsigned)wifi_channel);

	// Conta os pacotes processados pelo main (não é o contador do TX)
	uint32_t count = 0;
	while (1) {
		my_packet_t pacote;
		// Espera até 3 segundos por um pacote e retira-o da queue
		if (xQueueReceive(queue, &pacote, pdMS_TO_TICKS(3000))) {
			// Compara seq e count para identificar possíveis pacotes perdidos
			printf("RX seq=%" PRIu32 " count=%" PRIu32 " RSSI=%d dBm from %02x:%02x:%02x:%02x:%02x:%02x\n",
					 pacote.seq, ++count, pacote.rssi, pacote.mac[0], pacote.mac[1], pacote.mac[2], pacote.mac[3], pacote.mac[4], pacote.mac[5]);
		} else puts("No packets received in 3 s");
	}
}
