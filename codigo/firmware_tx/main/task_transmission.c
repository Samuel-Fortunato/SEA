#include <string.h>
#include "tx_runtime.h"
#include "esp_now.h"
#include "esp_random.h"
#include "esp_timer.h"

/**
 * @brief Constrói os canais de controlo a partir de amostras recentes.
 * @param ctx Contexto TX.
 * @param[out] control Canais a transmitir.
 * @return true se todas as amostras necessárias estiverem disponíveis e recentes.
 */
static bool read_control(tx_context_t *ctx, control_data_t *control)
{
	control_mode_t mode;
	bool flaps, gear;
	xSemaphoreTake(ctx->state_mutex, portMAX_DELAY);
	mode = ctx->state.config.mode;
	flaps = ctx->state.flaps;
	gear = ctx->state.gear;
	xSemaphoreGive(ctx->state_mutex);

	joystick_sample_t adc;
	if (xQueuePeek(ctx->adc_queue, &adc, 0) != pdTRUE ||
		esp_timer_get_time() - adc.timestamp_us > TX_INPUT_MAX_AGE_MS * 1000)
		return false;

	control->channels[CH_YAW] = adc.normalized[2];
	control->channels[CH_AUX] = adc.normalized[3];

	if (mode == MODE_IMU) {
		imu_sample_t imu;
		if (xQueuePeek(ctx->imu_queue, &imu, 0) != pdTRUE ||
			esp_timer_get_time() - imu.timestamp_us > TX_INPUT_MAX_AGE_MS * 1000)
			return false;

		control->channels[CH_ROLL] = imu.roll;
		control->channels[CH_PITCH] = imu.pitch;
	} else {
		control->channels[CH_ROLL] = adc.normalized[0];
		control->channels[CH_PITCH] = adc.normalized[1];
	}

	control->channels[CH_FLAPS] = flaps ? CONTROL_MAX : CONTROL_MIN;
	control->channels[CH_GEAR] = gear ? CONTROL_MAX : CONTROL_MIN;
	return true;
}

// Um único pedido de configuração ativo, com a mesma sequência nas tentativas.
typedef struct {
	bool active, ready_to_send;
	remote_request_type_t type;
	protocol_packet_t packet;
	unsigned attempts;
	int64_t deadline_us;
} pending_config_t;

/**
 * @brief Atualiza os contadores de envio fora do callback WiFi.
 */
static void record_send(tx_context_t *ctx, packet_type_t type, bool success, int64_t sent_us)
{
	taskENTER_CRITICAL(&ctx->diagnostics_lock);
	if (!success) {
		ctx->diagnostics.send_errors++;
	} else if (type == PACKET_CONTROL) {
		ctx->diagnostics.control_sent++;
		ctx->diagnostics.last_control_us = sent_us;
	}
	taskEXIT_CRITICAL(&ctx->diagnostics_lock);
}

/**
 * @brief Publica o resultado e termina o pedido de configuração ativo.
 */
static void finish_config(tx_context_t *ctx, pending_config_t *pending,
						  remote_status_t status, const rx_settings_t *config)
{
	remote_result_t result = { .type = pending->type, .status = status };
	if (config)
		result.config = *config;

	if (status == REMOTE_ERR_TIMEOUT) {
		taskENTER_CRITICAL(&ctx->diagnostics_lock);
		ctx->diagnostics.config_timeouts++;
		taskEXIT_CRITICAL(&ctx->diagnostics_lock);
	}
	// A interface só inicia outro pedido depois de consumir este resultado.
	xQueueOverwrite(ctx->remote_result_queue, &result);
	pending->active = false;
}

/**
 * @brief Recolhe um pedido da interface, sem bloquear a transmissão de CONTROL.
 */
static void start_config(tx_context_t *ctx, pending_config_t *pending,
						 uint32_t session_id, uint16_t *sequence)
{
	remote_request_t request;
	if (pending->active || uxQueueMessagesWaiting(ctx->remote_result_queue) ||
		xQueueReceive(ctx->remote_request_queue, &request, 0) != pdTRUE)
		return;

	*pending = (pending_config_t) {
		.active = true,
		.ready_to_send = true,
		.type = request.type,
		.packet.header = {
			.version = PROTOCOL_VERSION,
			.sequence = (*sequence)++,
			.session_id = session_id,
		},
		.deadline_us = esp_timer_get_time() + CONFIG_TIMEOUT_MS * 1000,
	};
	switch (request.type) {
	case REMOTE_CONFIG_GET:
		pending->packet.header.type = PACKET_CONFIG_GET;
		break;
	case REMOTE_CONFIG_SET:
		pending->packet.header.type = PACKET_CONFIG_SET;
		pending->packet.payload.config = request.config;
		break;
	default:
		finish_config(ctx, pending, REMOTE_ERR_PROTOCOL, NULL);
		break;
	}
}

/**
 * @brief Processa respostas válidas do peer, correspondentes ao pedido ativo.
 */
static void process_replies(tx_context_t *ctx, pending_config_t *pending)
{
	tx_reply_t reply;
	// Processar no máximo uma queue por ciclo para não atrasar CONTROL.
	for (unsigned i = 0; i < TX_REPLY_QUEUE_LEN &&
		 xQueueReceive(ctx->espnow_reply_queue, &reply, 0) == pdTRUE; i++) {
		protocol_packet_t packet;
		if (!pending->active || pending->attempts == 0 ||
			memcmp(reply.mac, ctx->peer_mac, sizeof(reply.mac)) != 0 ||
			protocol_decode(reply.bytes, reply.length, &packet) != ESP_OK ||
			packet.header.session_id != pending->packet.header.session_id ||
			packet.header.sequence != pending->packet.header.sequence)
			continue;

		if ((pending->type == REMOTE_CONFIG_GET && packet.header.type != PACKET_CONFIG_RESPONSE) ||
			(pending->type == REMOTE_CONFIG_SET && packet.header.type != PACKET_CONFIG_ACK))
			continue;

		taskENTER_CRITICAL(&ctx->diagnostics_lock);
		ctx->diagnostics.last_rssi = reply.rssi;
		taskEXIT_CRITICAL(&ctx->diagnostics_lock);

		if (pending->type == REMOTE_CONFIG_GET) {
			finish_config(ctx, pending, REMOTE_OK, &packet.payload.config);
		} else {
			remote_status_t status = REMOTE_ERR_PROTOCOL;
			switch (packet.payload.status) {
			case CONFIG_OK:          status = REMOTE_OK;          break;
			case CONFIG_ERR_INVALID: status = REMOTE_ERR_INVALID; break;
			case CONFIG_ERR_STORAGE: status = REMOTE_ERR_STORAGE; break;
			}
			finish_config(ctx, pending, status, NULL);
		}
	}
}

/**
 * @brief Agenda uma retransmissão ou termina o pedido após timeout.
 */
static void check_config_timeout(tx_context_t *ctx, pending_config_t *pending, int64_t now)
{
	if (!pending->active || now < pending->deadline_us)
		return;

	// Se nem foi possível obter um slot de envio, não bloquear a interface.
	if (pending->ready_to_send || pending->attempts >= CONFIG_MAX_ATTEMPTS) {
		finish_config(ctx, pending, REMOTE_ERR_TIMEOUT, NULL);
		return;
	}

	pending->ready_to_send = true;
	pending->deadline_us = now + CONFIG_TIMEOUT_MS * 1000;
}

/**
 * @brief Serializa e submete um pacote ao ESP-NOW.
 * @note ESP_OK só confirma que o driver aceitou o envio.
 */
static esp_err_t send_packet(tx_context_t *ctx, const protocol_packet_t *packet)
{
	uint8_t bytes[PROTOCOL_MAX_SIZE];
	size_t length;
	esp_err_t err = protocol_encode(packet, bytes, sizeof(bytes), &length);
	if (err != ESP_OK)
		return err;
	return esp_now_send(ctx->peer_mac, bytes, length);
}

void task_transmission(void *arg)
{
	tx_context_t *ctx = arg;
	uint32_t session_id = esp_random();
	uint16_t control_sequence = 0, config_sequence = 0;
	pending_config_t pending = {0};

	const int64_t control_period_us = CONTROL_PERIOD_MS * 1000;
	int64_t next_control_us = esp_timer_get_time();
	int64_t sent_us = 0;
	packet_type_t sent_type = PACKET_CONTROL;
	bool send_in_progress = false, callback_timed_out = false;
	bool last_was_control = false;
	unsigned control_failures = 0;

	while (1) {
		process_replies(ctx, &pending);
		start_config(ctx, &pending, session_id, &config_sequence);
		int64_t now = esp_timer_get_time();
		check_config_timeout(ctx, &pending, now);

		if (send_in_progress && !callback_timed_out &&
			now - sent_us >= TX_SEND_CALLBACK_TIMEOUT_MS * 1000) {
			// Não iniciar outro envio: um callback atrasado poderia ser confundido com o seguinte.
			callback_timed_out = true;
			taskENTER_CRITICAL(&ctx->diagnostics_lock);
			ctx->diagnostics.callback_timeouts++;
			taskEXIT_CRITICAL(&ctx->diagnostics_lock);
		}

		if (!send_in_progress) {
			bool control_due = now >= next_control_us;
			bool config_ready = pending.active && pending.ready_to_send;
			protocol_packet_t packet;
			bool send = false;

			// Normalmente CONFIG ocupa o intervalo entre dois CONTROL.
			// Se o rádio estiver lento, alternar para não bloquear CONFIG indefinidamente.
			if (config_ready && (!control_due || last_was_control)) {
				packet = pending.packet;
				pending.attempts++;
				pending.ready_to_send = false;
				pending.deadline_us = now + CONFIG_TIMEOUT_MS * 1000;
				send = true;
			} else if (control_due) {
				// Manter a cadência e saltar períodos perdidos, sem enviar em rajada.
				next_control_us += ((now - next_control_us) / control_period_us + 1) * control_period_us;
				packet = (protocol_packet_t) {
					.header = {
						.version = PROTOCOL_VERSION,
						.type = PACKET_CONTROL,
						.sequence = control_sequence,
						.session_id = session_id,
					},
				};
				// Sem amostras recentes, permitir que o failsafe do RX atue.
				send = read_control(ctx, &packet.payload.control);
			}

			if (send) {
				last_was_control = packet.header.type == PACKET_CONTROL;
				sent_type = packet.header.type;
				sent_us = esp_timer_get_time();
				esp_err_t err = send_packet(ctx, &packet);
				if (err == ESP_OK) {
					send_in_progress = true;
					callback_timed_out = false;
					if (last_was_control)
						control_sequence++;
				} else {
					record_send(ctx, sent_type, false, sent_us);
					if (last_was_control) {
						if (control_failures < TX_CONTROL_FAILURES_BEFORE_BACKOFF)
							control_failures++;
						if (control_failures >= TX_CONTROL_FAILURES_BEFORE_BACKOFF)
							next_control_us = esp_timer_get_time() + TX_CONTROL_RETRY_MS * 1000;
					}
					// Erros do driver podem ser transitórios; os de serialização não.
					if (!last_was_control &&
						(err == ESP_ERR_INVALID_ARG || err == ESP_ERR_INVALID_SIZE ||
						 err == ESP_ERR_NOT_SUPPORTED))
						finish_config(ctx, &pending, REMOTE_ERR_PROTOCOL, NULL);
				}
			}
		}

		// Acordar no callback de envio ou no próximo instante relevante.
		// A queue de pedidos/respostas é verificada pelo menos a cada 20 ms.
		now = esp_timer_get_time();
		int64_t wait_us = control_period_us;
		if (next_control_us > now && next_control_us - now < wait_us)
			wait_us = next_control_us - now;
		if (pending.active && pending.deadline_us > now && pending.deadline_us - now < wait_us)
			wait_us = pending.deadline_us - now;
		if (!send_in_progress && (now >= next_control_us || (pending.active && pending.ready_to_send)))
			wait_us = 1000;

		uint32_t status;
		if (xTaskNotifyWait(0, 0, &status, pdMS_TO_TICKS((wait_us + 999) / 1000)) == pdTRUE &&
			send_in_progress) {
			send_in_progress = false;
			bool success = status == ESP_NOW_SEND_SUCCESS;
			// Contabilizar o resultado real mesmo se o callback chegar atrasado.
			record_send(ctx, sent_type, success, sent_us);
			if (sent_type == PACKET_CONTROL) {
				if (success) {
					control_failures = 0;
				} else {
					if (control_failures < TX_CONTROL_FAILURES_BEFORE_BACKOFF)
						control_failures++;
					if (control_failures >= TX_CONTROL_FAILURES_BEFORE_BACKOFF)
						next_control_us = esp_timer_get_time() + TX_CONTROL_RETRY_MS * 1000;
				}
			}
		}
	}
}
