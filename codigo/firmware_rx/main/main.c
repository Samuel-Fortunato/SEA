/*
 * main.c - arranque do firmware RX (módulo de atuação).
 *
 * Responsabilidade (Diogo-tarefas.md, ponto 5): inicializar drivers, NVS,
 * contexto, fila, peer e callbacks e criar as tasks segundo os contratos.
 *
 * Ordem (contratos-firmware.md, "Inicialização"):
 *   1. radio_init(): NVS + Wi-Fi (Station, canal 1, sem power saving) + ESP-NOW.
 *   2. rx_settings_load(): configuração da NVS (ou defaults). Se falhar, usa os
 *      defaults só em RAM e NÃO apaga a NVS.
 *   3. servo_init(): PWM a 50 Hz em GPIO20-23 com os limites seguros fixos e os
 *      servos logo no centro (centrar no arranque).
 *   4. Contexto e rx_queue (antes de registar os callbacks).
 *   5. Peer ESP-NOW = MAC do TX (unicast).
 *   6. Tasks de atuação e diagnóstico.
 *   7. Callbacks de envio e receção (por último: tudo o que usam já existe).
 *
 * ANTES DO TESTE COM O TX: escrever em TX_PEER_MAC o MAC da placa TX
 * (o próprio firmware/teste do TX imprime-o no arranque).
 */
#include <string.h>         // memcpy
#include "esp_log.h"        // ESP_LOGI / ESP_LOGW / ESP_LOGE
#include "esp_err.h"        // ESP_ERROR_CHECK
#include "esp_now.h"        // esp_now_add_peer, esp_now_register_*_cb
#include "esp_wifi.h"       // esp_wifi_get_mac
#include "esp_timer.h"      // esp_timer_get_time
#include "radio.h"          // radio_init
#include "servo.h"          // servo_init
#include "rx_settings.h"      // rx_settings_load, RX_SERVO_SAFE_*
#include "rx_pinout.h"      // RX_SERVO_1..4
#include "rx_runtime.h"      // rx_context_t, rx_packet_t, tasks e constantes

/*
 * TAG
 * Etiqueta das mensagens de log do arranque.
 */
static const char *TAG = "FIRMWARE_RX";

/*
 * RX_WIFI_CHANNEL
 * Canal Wi-Fi do ESP-NOW (contrato: canal inicial 1). Tem de ser igual no TX.
 */
#define RX_WIFI_CHANNEL 1

/*
 * TX_PEER_MAC
 * MAC (Station) da placa TX. Só são aceites pacotes vindos deste MAC e as
 * respostas são enviadas para ele. MAC do TX do Samuel (pinout.md). Para o
 * test_rx_fake_tx, trocar pelo MAC que esse teste imprime.
 */
#define TX_PEER_MAC { 0x20, 0x6E, 0xF1, 0x18, 0xC1, 0xF4 }

/*
 * ctx
 * Contexto partilhado do RX. static: existe durante todo o programa (as tasks
 * e os callbacks guardam/usam um ponteiro para ele).
 */
static rx_context_t ctx = {
    .peer_mac = TX_PEER_MAC,
    .diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};

/*
 * on_receive
 * O que faz: callback do ESP-NOW chamado na task do Wi-Fi quando chega um
 *   pacote. Não bloqueia nem descodifica: regista o instante de chegada, copia
 *   os bytes, o MAC e o RSSI para um rx_packet_t e põe-no na rx_queue com
 *   timeout 0. Se a fila estiver cheia, conta em diagnostics.queue_drops.
 * Parâmetros:
 *   info - origem (src_addr) e metadados do rádio (rx_ctrl->rssi).
 *   data - bytes recebidos (só válidos durante o callback).
 *   len  - número de bytes.
 * Devolve: nada.
 */
static void on_receive(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    int64_t now = esp_timer_get_time();     // instante de chegada (antes de tudo)

    // Tamanho impossível para o protocolo: nem vale a pena pôr na fila
    if (!info || !data || len <= 0 || len > PROTOCOL_MAX_SIZE) {
        taskENTER_CRITICAL(&ctx.diagnostics_lock);
        ctx.diagnostics.received++;
        ctx.diagnostics.invalid++;
        taskEXIT_CRITICAL(&ctx.diagnostics_lock);
        return;
    }

    rx_packet_t packet = {
        .length = (uint16_t)len,
        .rssi = info->rx_ctrl ? (int8_t)info->rx_ctrl->rssi : 0,
        .received_us = now,
    };
    memcpy(packet.bytes, data, len);
    memcpy(packet.mac, info->src_addr, sizeof(packet.mac));

    if (xQueueSend(ctx.rx_queue, &packet, 0) != pdTRUE) {
        taskENTER_CRITICAL(&ctx.diagnostics_lock);
        ctx.diagnostics.queue_drops++;
        taskEXIT_CRITICAL(&ctx.diagnostics_lock);
    }
}

/*
 * on_send_done
 * O que faz: callback do ESP-NOW quando um envio termina. Só acorda a task de
 *   atuação (que espera com ulTaskNotifyTake), para haver um envio de cada vez.
 * Parâmetros:
 *   tx_info - informação do envio (não usada).
 *   status  - ESP_NOW_SEND_SUCCESS ou ESP_NOW_SEND_FAIL (não é o ACK da aplicação).
 * Devolve: nada.
 */
static void on_send_done(const esp_now_send_info_t *tx_info, esp_now_send_status_t status)
{
    (void)tx_info;
    (void)status;
    if (ctx.actuation_task)
        xTaskNotifyGive(ctx.actuation_task);
}

/*
 * app_main
 * O que faz: inicializa tudo pela ordem descrita no topo e termina (as tasks
 *   continuam a correr).
 * Parâmetros: nenhum. Devolve: nada.
 * Erros de hardware/memória param o programa com ESP_ERROR_CHECK
 * (CONFIG_ESP_SYSTEM_PANIC_PRINT_HALT=y: fica parado a mostrar o erro).
 */
void app_main(void)
{
    // 1. NVS + Wi-Fi + ESP-NOW (radio_init chama nvs_flash_init; não apaga a NVS)
    ESP_ERROR_CHECK(radio_init(RX_WIFI_CHANNEL, WIFI_PS_NONE, RADIO_TX_POWER_DEFAULT));

    // 2. Configuração: em caso de erro usa os defaults só em RAM
    esp_err_t err = rx_settings_load(&ctx.config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Configuracao da NVS invalida/ilegivel (%s); a usar defaults em RAM",
                 esp_err_to_name(err));
        rx_settings_defaults(&ctx.config);
        ctx.diagnostics.config_errors++;    // as tasks ainda não existem: sem lock
    }

    // 3. Servos: limites seguros fixos no driver, pulso inicial = centro configurado
    const gpio_num_t pins[SERVO_COUNT] = { RX_SERVO_1, RX_SERVO_2, RX_SERVO_3, RX_SERVO_4 };
    servo_channel_config_t channels[SERVO_COUNT];   // configuração de cada canal PWM
    for (unsigned i = 0; i < SERVO_COUNT; i++) {
        channels[i] = (servo_channel_config_t) {
            .gpio = pins[i],
            .min_us = RX_SERVO_SAFE_MIN_US,
            .max_us = RX_SERVO_SAFE_MAX_US,
            .initial_us = ctx.config.servos[i].center_us,
        };
        ctx.diagnostics.pwm_us[i] = ctx.config.servos[i].center_us;
    }
    ESP_ERROR_CHECK(servo_init(channels, SERVO_COUNT));
    ctx.diagnostics.link = RX_WAITING;

    // 4. Fila de pacotes recebidos (o callback copia para aqui)
    ctx.rx_queue = xQueueCreate(RX_QUEUE_LEN, sizeof(rx_packet_t));
    if (ctx.rx_queue == NULL)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);

    // 5. Peer unicast = TX (canal 0 = canal atual; sem encriptação)
    esp_now_peer_info_t peer = {
        .channel = 0,
        .ifidx = WIFI_IF_STA,
        .encrypt = false,
    };
    memcpy(peer.peer_addr, ctx.peer_mac, sizeof(peer.peer_addr));
    err = esp_now_add_peer(&peer);
    if (err != ESP_OK)
        ESP_LOGE(TAG, "esp_now_add_peer falhou (%s): confirmar TX_PEER_MAC em main.c",
                 esp_err_to_name(err));

    // 6. Tasks (o handle da atuação fica em ctx antes de registar o callback de envio)
    if (xTaskCreate(task_actuation, "actuation", RX_ACTUATION_STACK_BYTES, &ctx,
                    RX_ACTUATION_PRIORITY, &ctx.actuation_task) != pdPASS)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    if (xTaskCreate(task_diagnostics, "diagnostics", RX_DIAGNOSTICS_STACK_BYTES, &ctx,
                    RX_DIAGNOSTICS_PRIORITY, NULL) != pdPASS)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);

    // 7. Callbacks por último
    ESP_ERROR_CHECK(esp_now_register_send_cb(on_send_done));
    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_receive));

    // Informação útil para confirmar os MAC das duas placas
    uint8_t own_mac[6];
    ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA, own_mac));
    ESP_LOGI(TAG, "RX pronto no canal %d. MAC deste RX: %02x:%02x:%02x:%02x:%02x:%02x",
             RX_WIFI_CHANNEL, own_mac[0], own_mac[1], own_mac[2], own_mac[3], own_mac[4], own_mac[5]);
    ESP_LOGI(TAG, "TX aceite: %02x:%02x:%02x:%02x:%02x:%02x",
             ctx.peer_mac[0], ctx.peer_mac[1], ctx.peer_mac[2],
             ctx.peer_mac[3], ctx.peer_mac[4], ctx.peer_mac[5]);
}
