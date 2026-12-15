/*
 * main.c - "TX falso" para testar o firmware_rx completo com DUAS placas.
 *
 * Não faz parte do firmware: substitui o TX do Samuel enquanto este não está
 * pronto. Usa o protocolo real (protocol_encode/decode) e o ESP-NOW real.
 *
 * Preparação:
 *   1. Gravar este teste na placa A e ver no monitor "MAC deste TX falso".
 *   2. Escrever esse MAC em TX_PEER_MAC no firmware_rx/main/main.c, compilar e
 *      gravar o firmware_rx na placa B (servos opcionais em GPIO20-23, 5 V externos).
 *   3. Abrir os dois monitores.
 *
 * Ciclo repetido (aprox. 13 s), sempre a enviar CONTROL a 50 Hz exceto na pausa:
 *   a) 5 s: Roll e Pitch em rampa triangular de -max a +max (período 2 s).
 *   b) CONFIG_GET -> imprime a configuração do RX.
 *   c) CONFIG_SET com o servo 4 invertido -> espera ACK 0; GET confirma.
 *   d) 3 s com Yaw a variar: no RX, o PWM do servo 4 anda ao contrário.
 *   e) CONFIG_SET com a configuração original -> ACK 0.
 *   f) CONFIG_SET inválido (centro = mínimo no servo 1) -> ACK 1.
 *   g) Pausa de 1 s sem CONTROL: o RX tem de mostrar FAILSAFE e voltar depois.
 * Envia para broadcast (não precisa do MAC do RX); o RX responde em unicast.
 */
#include <stdio.h>          // printf, puts
#include <string.h>         // memcpy
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_err.h"        // ESP_ERROR_CHECK
#include "esp_now.h"        // esp_now_send, esp_now_add_peer, esp_now_register_recv_cb
#include "esp_wifi.h"       // esp_wifi_get_mac
#include "esp_timer.h"      // esp_timer_get_time
#include "esp_random.h"     // esp_random (sessão)
#include "radio.h"          // radio_init
#include "protocol.h"       // protocol_encode/decode, constantes

/*
 * broadcast
 * Endereço de destino de todos os envios deste teste.
 */
static const uint8_t broadcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

/*
 * reply_t / replies
 * Resposta do RX copiada pelo callback (bytes e comprimento) e fila onde fica.
 */
typedef struct {
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    int length;
} reply_t;
static QueueHandle_t replies;

/*
 * session, control_seq, config_seq, next_control_us, channels
 * Sessão desta execução, contadores independentes de CONTROL e CONFIG, instante
 * do próximo CONTROL e valores atuais dos 6 canais.
 */
static uint32_t session;
static uint16_t control_seq;
static uint16_t config_seq;
static int64_t next_control_us;
static control_value_t channels[CH_COUNT] = { 0, 0, 0, 0, CONTROL_MIN, CONTROL_MIN };

/*
 * on_receive
 * O que faz: callback ESP-NOW; copia a resposta para a fila sem bloquear.
 * Parâmetros: info (não usado), data/len - bytes recebidos.
 * Devolve: nada.
 */
static void on_receive(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    (void)info;
    if (!data || len <= 0 || len > PROTOCOL_MAX_SIZE)
        return;
    reply_t r = { .length = len };
    memcpy(r.bytes, data, len);
    xQueueSend(replies, &r, 0);
}

/*
 * send
 * O que faz: serializa e envia um pacote em broadcast.
 * Parâmetros: packet - pacote a enviar. Devolve: nada.
 */
static void send(const protocol_packet_t *packet)
{
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    size_t length;
    ESP_ERROR_CHECK(protocol_encode(packet, bytes, sizeof(bytes), &length));
    esp_err_t err = esp_now_send(broadcast, bytes, length);
    if (err != ESP_OK)
        printf("esp_now_send failed: %s\n", esp_err_to_name(err));
}

/*
 * control_tick
 * O que faz: envia um CONTROL com os canais atuais se já passaram 20 ms.
 * Parâmetros: nenhum. Devolve: nada.
 */
static void control_tick(void)
{
    int64_t now = esp_timer_get_time();
    if (now < next_control_us)
        return;
    next_control_us = now + CONTROL_PERIOD_MS * 1000;

    protocol_packet_t p = { .header = { PROTOCOL_VERSION, PACKET_CONTROL, ++control_seq, session } };
    for (unsigned c = 0; c < CH_COUNT; c++)
        p.payload.control.channels[c] = channels[c];
    send(&p);
}

/*
 * triangle
 * O que faz: rampa triangular entre CONTROL_MIN e CONTROL_MAX com período de 2 s.
 * Parâmetros: now_us - tempo atual em us. Devolve: valor do canal.
 */
static control_value_t triangle(int64_t now_us)
{
    int32_t phase = (int32_t)((now_us / 1000) % 2000);             // 0..1999 ms
    int32_t up = phase < 1000 ? phase : 2000 - phase;              // 0..1000
    return (control_value_t)(CONTROL_MIN + (int32_t)2 * CONTROL_MAX * up / 1000);
}

/*
 * run_control
 * O que faz: envia CONTROL a 50 Hz durante duration_ms, a mexer nos canais.
 * Parâmetros:
 *   duration_ms - duração.
 *   yaw_only    - false: Roll/Pitch em rampa; true: só o Yaw em rampa.
 * Devolve: nada.
 */
static void run_control(int duration_ms, bool yaw_only)
{
    int64_t end = esp_timer_get_time() + (int64_t)duration_ms * 1000;
    while (esp_timer_get_time() < end) {
        control_value_t v = triangle(esp_timer_get_time());
        channels[CH_ROLL] = yaw_only ? 0 : v;
        channels[CH_PITCH] = yaw_only ? 0 : (control_value_t)-v;
        channels[CH_YAW] = yaw_only ? v : 0;
        control_tick();
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    channels[CH_ROLL] = channels[CH_PITCH] = channels[CH_YAW] = 0;
}

/*
 * request
 * O que faz: envia um CONFIG_GET (set = NULL) ou CONFIG_SET e espera a resposta
 *   com a mesma sessão/sequência: timeout 250 ms, até 3 tentativas, sempre a
 *   manter o CONTROL a 50 Hz (contratos-firmware.md).
 * Parâmetros:
 *   set    - configuração a enviar, ou NULL para GET.
 *   config - [saída] configuração recebida (GET), pode ser NULL.
 * Devolve: estado do ACK (0, 1, 2) no SET; 0 no GET com resposta; -1 sem resposta.
 */
static int request(const rx_settings_t *set, rx_settings_t *config)
{
    packet_type_t expected = set ? PACKET_CONFIG_ACK : PACKET_CONFIG_RESPONSE;
    protocol_packet_t p = {
        .header = { PROTOCOL_VERSION, set ? PACKET_CONFIG_SET : PACKET_CONFIG_GET,
                    ++config_seq, session },
    };
    if (set)
        p.payload.config = *set;

    for (int attempt = 1; attempt <= CONFIG_MAX_ATTEMPTS; attempt++) {
        send(&p);
        int64_t deadline = esp_timer_get_time() + CONFIG_TIMEOUT_MS * 1000;
        while (esp_timer_get_time() < deadline) {
            control_tick();
            reply_t r;
            protocol_packet_t answer;
            if (xQueueReceive(replies, &r, pdMS_TO_TICKS(5)) != pdTRUE)
                continue;
            if (protocol_decode(r.bytes, r.length, &answer) != ESP_OK ||
                    answer.header.type != expected || answer.header.session_id != session ||
                    answer.header.sequence != config_seq)
                continue;   // resposta antiga ou de outro pedido
            if (attempt > 1)
                printf("  (answered on attempt %d)\n", attempt);
            if (set)
                return answer.payload.status;
            if (config)
                *config = answer.payload.config;
            return 0;
        }
    }
    return -1;
}

/*
 * print_config
 * O que faz: imprime servos, curvas e mixing de uma configuração RX.
 * Parâmetros: c - configuração. Devolve: nada.
 */
static void print_config(const rx_settings_t *c)
{
    for (unsigned s = 0; s < SERVO_COUNT; s++)
        printf("  servo %u: %u/%u/%u us inverted=%d mix=%d,%d,%d,%d,%d,%d\n", s + 1,
               c->servos[s].min_us, c->servos[s].center_us, c->servos[s].max_us,
               c->servos[s].inverted, c->mixing[s][0], c->mixing[s][1], c->mixing[s][2],
               c->mixing[s][3], c->mixing[s][4], c->mixing[s][5]);
    for (unsigned ch = 0; ch < CH_COUNT; ch++)
        printf("  curve %u: type=%d intensity=%u\n", ch, c->curves[ch].type, c->curves[ch].intensity);
}

/*
 * app_main
 * O que faz: inicializa o rádio e repete o ciclo descrito no topo.
 * Parâmetros: nenhum. Devolve: nada (nunca termina).
 */
void app_main(void)
{
    replies = xQueueCreate(4, sizeof(reply_t));
    if (!replies)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);

    ESP_ERROR_CHECK(radio_init(1, WIFI_PS_NONE, RADIO_TX_POWER_DEFAULT));
    esp_now_peer_info_t peer = { .channel = 0, .ifidx = WIFI_IF_STA, .encrypt = false };
    memcpy(peer.peer_addr, broadcast, 6);
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));
    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_receive));

    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA, mac));
    printf("\nMAC deste TX falso: %02x:%02x:%02x:%02x:%02x:%02x\n",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    printf("No firmware_rx/main/main.c: #define TX_PEER_MAC { 0x%02x, 0x%02x, 0x%02x, 0x%02x, 0x%02x, 0x%02x }\n",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    session = esp_random();
    printf("Session 0x%08lx\n", (unsigned long)session);

    for (int cycle = 1;; cycle++) {
        printf("\n===== Cycle %d =====\n", cycle);

        // a)
        puts("a) 5 s: Roll/Pitch ramps (RX PWM of servos 1-3 must move)");
        run_control(5000, false);

        // b)
        rx_settings_t original;
        if (request(NULL, &original) != 0) {
            puts("b) CONFIG_GET: no answer (check TX_PEER_MAC on the RX and channel 1) - FAIL");
            continue;
        }
        puts("b) CONFIG_GET answered - PASS");
        print_config(&original);

        // c)
        rx_settings_t modified = original;
        modified.servos[3].inverted = !original.servos[3].inverted;
        int status = request(&modified, NULL);
        rx_settings_t check;
        bool applied = request(NULL, &check) == 0 && check.servos[3].inverted == modified.servos[3].inverted;
        printf("c) SET servo 4 inverted=%d: ACK %d, GET confirms: %s\n",
               modified.servos[3].inverted, status, status == 0 && applied ? "PASS" : "FAIL");

        // d)
        puts("d) 3 s: Yaw ramp (servo 4 moves in the opposite direction)");
        run_control(3000, true);

        // e)
        status = request(&original, NULL);
        printf("e) SET original configuration: ACK %d %s\n", status, status == 0 ? "PASS" : "FAIL");

        // f)
        rx_settings_t bad = original;
        bad.servos[0].center_us = bad.servos[0].min_us;
        status = request(&bad, NULL);
        printf("f) SET invalid configuration: ACK %d %s\n", status, status == 1 ? "PASS" : "FAIL");

        // g)
        puts("g) 1 s without CONTROL: RX must show FAILSAFE and center the servos");
        vTaskDelay(pdMS_TO_TICKS(1000));
        next_control_us = 0;
    }
}
