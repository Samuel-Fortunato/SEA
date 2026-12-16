/*
 * main.c - teste da task_actuation do firmware_rx (sem Wi-Fi e sem segunda placa).
 *
 * Compila os ficheiros firmware_rx/main/task_actuation.c e rx_settings.c tal como
 * estão. Este main faz o papel:
 *   - do main.c do RX: servo_init em GPIO20-23, contexto, rx_queue e a task;
 *   - do callback de receção: põe pacotes (feitos com protocol_encode) na
 *     rx_queue, com o MAC do "TX" e o instante de chegada;
 *   - do Wi-Fi: o CMake troca esp_now_send() por __wrap_esp_now_send() (abaixo),
 *     que guarda a resposta da task numa fila para o teste a verificar.
 *
 * Verifica: PWM (curvas, mixing, saturação, inversão), duplicados/antigos,
 * MAC errado, pacotes inválidos, GET/SET/ACK, SET repetido, persistência na NVS
 * (namespace "sea_rx_acttest") e failsafe de 200 ms.
 *
 * Ligações: só a placa. Os servos em GPIO20-23 são opcionais (5 V externos e GND
 * comum); se ligados, SEM o painel montado, porque o teste vai aos extremos 500-2500 us.
 */
#include <stdio.h>          // printf, puts
#include <string.h>         // memcpy, memcmp
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_err.h"        // ESP_ERROR_CHECK
#include "esp_timer.h"      // esp_timer_get_time
#include "nvs_flash.h"      // nvs_flash_init
#include "servo.h"          // servo_init
#include "rx_settings.h"      // rx_settings_defaults, rx_settings_load, RX_SERVO_SAFE_*
#include "rx_pinout.h"      // RX_SERVO_1..4
#include "rx_runtime.h"      // rx_context_t, rx_packet_t, task_actuation

/*
 * SESSION
 * Sessão do "TX" simulado (no TX real é gerada no arranque).
 */
#define SESSION 0x12345678u

/*
 * ctx
 * Contexto partilhado, como no firmware final. peer_mac = MAC do TX simulado.
 */
static rx_context_t ctx = {
    .peer_mac = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 },
    .diagnostics_lock = portMUX_INITIALIZER_UNLOCKED,
};

/*
 * other_mac
 * MAC de uma placa desconhecida (os pacotes dela têm de ser ignorados).
 */
static const uint8_t other_mac[6] = { 0x02, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE };

/*
 * reply_t / reply_queue
 * Resposta enviada pela task (bytes, comprimento e se foi para o MAC certo).
 * reply_queue guarda as respostas até o teste as ler.
 */
typedef struct {
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    size_t length;
    bool to_peer;
} reply_t;
static QueueHandle_t reply_queue;

/*
 * all_passed
 * Fica false logo que um teste falhe.
 */
static bool all_passed = true;

/*
 * __wrap_esp_now_send
 * O que faz: substitui esp_now_send() só neste teste (opção --wrap do linker).
 *   Guarda a resposta em reply_queue e faz o que o callback de envio do main.c
 *   faz: xTaskNotifyGive(ctx.actuation_task).
 * Parâmetros: os mesmos de esp_now_send (MAC de destino, bytes, comprimento).
 * Devolve: ESP_OK (ou ESP_ERR_INVALID_SIZE se o comprimento for impossível).
 */
esp_err_t __wrap_esp_now_send(const uint8_t *peer_addr, const uint8_t *data, size_t len)
{
    if (len > PROTOCOL_MAX_SIZE)
        return ESP_ERR_INVALID_SIZE;

    reply_t reply = { .length = len };
    memcpy(reply.bytes, data, len);
    reply.to_peer = memcmp(peer_addr, ctx.peer_mac, 6) == 0;
    xQueueSend(reply_queue, &reply, 0);

    xTaskNotifyGive(ctx.actuation_task);
    return ESP_OK;
}

/*
 * result
 * O que faz: imprime "nome: PASS/FAIL" e atualiza all_passed.
 * Parâmetros:
 *   name - descrição do teste.
 *   ok   - resultado.
 * Devolve: nada.
 */
static void result(const char *name, bool ok)
{
    printf("%-52s %s\n", name, ok ? "PASS" : "FAIL");
    if (!ok)
        all_passed = false;
}

/*
 * inject
 * O que faz: faz de callback de receção: põe bytes na rx_queue e dá tempo à
 *   task para os tratar.
 * Parâmetros:
 *   bytes       - pacote serializado.
 *   length      - número de bytes.
 *   mac         - MAC de origem.
 *   received_us - instante de chegada a registar.
 * Devolve: nada.
 */
static void inject(const uint8_t *bytes, size_t length, const uint8_t *mac, int64_t received_us)
{
    rx_packet_t packet = { .length = (uint16_t)length, .rssi = -42, .received_us = received_us };
    memcpy(packet.bytes, bytes, length);
    memcpy(packet.mac, mac, 6);
    xQueueSend(ctx.rx_queue, &packet, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(10));
}

/*
 * send_packet
 * O que faz: serializa um pacote com protocol_encode e injeta-o com o MAC do TX.
 * Parâmetros:
 *   packet - pacote a enviar.
 *   mac    - MAC de origem.
 * Devolve: nada.
 */
static void send_packet(const protocol_packet_t *packet, const uint8_t *mac)
{
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    size_t length;
    ESP_ERROR_CHECK(protocol_encode(packet, bytes, sizeof(bytes), &length));
    inject(bytes, length, mac, esp_timer_get_time());
}

/*
 * send_control
 * O que faz: envia um CONTROL do TX simulado.
 * Parâmetros:
 *   session, seq            - cabeçalho.
 *   roll, pitch, yaw, flaps - canais (AUX = 0; Gear = -flaps para variar).
 * Devolve: nada.
 */
static void send_control(uint32_t session, uint16_t seq, int16_t roll, int16_t pitch,
                         int16_t yaw, int16_t flaps)
{
    protocol_packet_t p = {
        .header = { PROTOCOL_VERSION, PACKET_CONTROL, seq, session },
        .payload.control.channels = { roll, pitch, yaw, 0, flaps, (int16_t)-flaps },
    };
    send_packet(&p, ctx.peer_mac);
}

/*
 * send_config
 * O que faz: envia um CONFIG_GET (config = NULL) ou CONFIG_SET do TX simulado.
 * Parâmetros:
 *   seq    - sequência do pedido.
 *   config - configuração do SET, ou NULL para GET.
 * Devolve: nada.
 */
static void send_config(uint16_t seq, const rx_settings_t *config)
{
    protocol_packet_t p = {
        .header = { PROTOCOL_VERSION, config ? PACKET_CONFIG_SET : PACKET_CONFIG_GET,
                    seq, SESSION },
    };
    if (config)
        p.payload.config = *config;
    send_packet(&p, ctx.peer_mac);
}

/*
 * get_reply
 * O que faz: lê e descodifica a próxima resposta da task (espera até 100 ms).
 * Parâmetros:
 *   out - [saída] resposta descodificada.
 * Devolve: true se havia resposta válida, enviada para o MAC do TX.
 */
static bool get_reply(protocol_packet_t *out)
{
    reply_t reply;
    if (xQueueReceive(reply_queue, &reply, pdMS_TO_TICKS(100)) != pdTRUE)
        return false;
    return reply.to_peer && protocol_decode(reply.bytes, reply.length, out) == ESP_OK;
}

/*
 * ack_is
 * O que faz: confirma que a próxima resposta é um CONFIG_ACK com o estado,
 *   a sessão e a sequência esperados.
 * Parâmetros:
 *   seq    - sequência do pedido.
 *   status - estado esperado.
 * Devolve: true se tudo coincidir.
 */
static bool ack_is(uint16_t seq, config_status_t status)
{
    protocol_packet_t r;
    return get_reply(&r) && r.header.type == PACKET_CONFIG_ACK &&
           r.header.sequence == seq && r.header.session_id == SESSION &&
           r.payload.status == status;
}

/*
 * diag
 * O que faz: copia ctx.diagnostics numa secção crítica curta.
 * Parâmetros: nenhum. Devolve: a cópia.
 */
static rx_diagnostics_t diag(void)
{
    rx_diagnostics_t d;
    taskENTER_CRITICAL(&ctx.diagnostics_lock);
    d = ctx.diagnostics;
    taskEXIT_CRITICAL(&ctx.diagnostics_lock);
    return d;
}

/*
 * pwm_is
 * O que faz: compara os pulsos atuais com os esperados; se diferentes, imprime-os.
 * Parâmetros:
 *   s1..s4 - pulsos esperados (us).
 * Devolve: true se iguais.
 */
static bool pwm_is(unsigned s1, unsigned s2, unsigned s3, unsigned s4)
{
    rx_diagnostics_t d = diag();
    bool ok = d.pwm_us[0] == s1 && d.pwm_us[1] == s2 && d.pwm_us[2] == s3 && d.pwm_us[3] == s4;
    if (!ok)
        printf("    PWM = %u/%u/%u/%u, expected %u/%u/%u/%u\n", d.pwm_us[0], d.pwm_us[1],
               d.pwm_us[2], d.pwm_us[3], s1, s2, s3, s4);
    return ok;
}

/*
 * same_config
 * O que faz: compara duas configurações campo a campo (sem memcmp por causa do padding).
 * Parâmetros: a, b - configurações. Devolve: true se iguais.
 */
static bool same_config(const rx_settings_t *a, const rx_settings_t *b)
{
    for (unsigned s = 0; s < SERVO_COUNT; s++) {
        if (a->servos[s].min_us != b->servos[s].min_us ||
                a->servos[s].center_us != b->servos[s].center_us ||
                a->servos[s].max_us != b->servos[s].max_us ||
                a->servos[s].inverted != b->servos[s].inverted)
            return false;
        for (unsigned c = 0; c < CH_COUNT; c++)
            if (a->mixing[s][c] != b->mixing[s][c])
                return false;
    }
    for (unsigned c = 0; c < CH_COUNT; c++)
        if (a->curves[c].type != b->curves[c].type ||
                a->curves[c].intensity != b->curves[c].intensity)
            return false;
    return true;
}

/*
 * get_config_is
 * O que faz: envia um CONFIG_GET e confirma que a resposta repete sessão/sequência
 *   e traz a configuração esperada.
 * Parâmetros:
 *   seq      - sequência do pedido.
 *   expected - configuração esperada.
 * Devolve: true se tudo coincidir.
 */
static bool get_config_is(uint16_t seq, const rx_settings_t *expected)
{
    protocol_packet_t r;
    send_config(seq, NULL);
    return get_reply(&r) && r.header.type == PACKET_CONFIG_RESPONSE &&
           r.header.sequence == seq && r.header.session_id == SESSION &&
           same_config(&r.payload.config, expected);
}

/*
 * app_main
 * O que faz: prepara o contexto, cria a task_actuation e corre os testes por ordem.
 * Parâmetros: nenhum. Devolve: nada.
 */
void app_main(void)
{
    rx_settings_t defaults;
    rx_settings_defaults(&defaults);

    // 1. Preparação (como o main.c do RX, mas sem rádio)
    ESP_ERROR_CHECK(nvs_flash_init());
    ctx.config = defaults;  // começar sempre dos defaults, para resultados fixos

    const gpio_num_t pins[SERVO_COUNT] = { RX_SERVO_1, RX_SERVO_2, RX_SERVO_3, RX_SERVO_4 };
    servo_channel_config_t channels[SERVO_COUNT];
    for (unsigned i = 0; i < SERVO_COUNT; i++)
        channels[i] = (servo_channel_config_t) { pins[i], RX_SERVO_SAFE_MIN_US,
                                                 RX_SERVO_SAFE_MAX_US, defaults.servos[i].center_us };
    ESP_ERROR_CHECK(servo_init(channels, SERVO_COUNT));

    ctx.rx_queue = xQueueCreate(RX_QUEUE_LEN, sizeof(rx_packet_t));
    reply_queue = xQueueCreate(4, sizeof(reply_t));
    if (!ctx.rx_queue || !reply_queue)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    if (xTaskCreate(task_actuation, "actuation", RX_ACTUATION_STACK_BYTES, &ctx,
                    RX_ACTUATION_PRIORITY, &ctx.actuation_task) != pdPASS)
        ESP_ERROR_CHECK(ESP_ERR_NO_MEM);
    vTaskDelay(pdMS_TO_TICKS(20));

    puts("\n---------- RX actuation test ----------");
    rx_diagnostics_t before;    // contadores antes de cada caso
    protocol_packet_t reply;    // resposta lida (quando não deve haver nenhuma)

    // 2. Arranque: à espera, servos ao centro
    result("Startup: WAITING, servos centered", diag().link == RX_WAITING &&
           pwm_is(1500, 1500, 1500, 1500));

    // 3. CONTROL ao centro -> ligação ativa, sem resposta ao TX
    send_control(SESSION, 1, 0, 0, 0, CONTROL_MAX);
    result("CONTROL center: CONNECTED, 1500 us", diag().link == RX_CONNECTED &&
           pwm_is(1500, 1500, 1500, 1500));
    result("Flaps/Gear do not move servos (default mixing)", pwm_is(1500, 1500, 1500, 1500));
    result("No reply to CONTROL", !get_reply(&reply));

    // 4. Extremos e meio curso (curvas lineares): S1=+Roll S2=-Roll S3=Pitch S4=Yaw
    send_control(SESSION, 2, CONTROL_MAX, CONTROL_MIN, 16384, CONTROL_MIN);
    result("Roll max, Pitch min, Yaw half -> 2500/500/500/2000", pwm_is(2500, 500, 500, 2000));

    // 5. Duplicado e antigo da mesma sessão: ignorados e contados como inválidos
    before = diag();
    send_control(SESSION, 2, 0, 0, 0, CONTROL_MIN);
    send_control(SESSION, 1, 0, 0, 0, CONTROL_MIN);
    result("Duplicate and old sequence ignored", pwm_is(2500, 500, 500, 2000) &&
           diag().invalid == before.invalid + 2);

    // 6. TX reiniciado (sessão nova) e volta da sequência 65535 -> 0
    send_control(SESSION + 1, 65535, 0, 0, 0, CONTROL_MIN);
    bool new_session = pwm_is(1500, 1500, 1500, 1500);
    send_control(SESSION + 1, 0, CONTROL_MAX, 0, 0, CONTROL_MIN);
    result("New session accepted, sequence wraps 65535 -> 0",
           new_session && pwm_is(2500, 500, 1500, 1500));

    // 7. MAC desconhecido e pacote com tamanho errado
    before = diag();
    protocol_packet_t foreign = {
        .header = { PROTOCOL_VERSION, PACKET_CONTROL, 1000, SESSION + 1 },
        .payload.control.channels = { CONTROL_MIN, 0, 0, 0, CONTROL_MIN, CONTROL_MIN },
    };
    send_packet(&foreign, other_mac);
    const uint8_t garbage[5] = { 1, 1, 0, 0, 0 };
    inject(garbage, sizeof(garbage), ctx.peer_mac, esp_timer_get_time());
    result("Unknown MAC and short packet ignored", pwm_is(2500, 500, 1500, 1500) &&
           diag().invalid == before.invalid + 2 && diag().received == before.received + 2 &&
           !get_reply(&reply));

    // 8. GET devolve a configuração ativa (defaults) com sessão/sequência do pedido
    result("GET returns active configuration", get_config_is(10, &defaults));

    // 9. SET válido: curvas expo/S a 100 %, S1 1100-1900, S4 invertido, Yaw no S3
    rx_settings_t example = defaults;
    example.servos[0] = (servo_config_t) { 1100, 1500, 1900, false };
    example.servos[3].inverted = true;
    example.curves[CH_ROLL] = (curve_config_t) { CURVE_EXPONENTIAL, 100 };
    example.curves[CH_PITCH] = (curve_config_t) { CURVE_SIGMOID, 100 };
    example.mixing[2][CH_YAW] = 500;
    send_config(11, &example);
    result("Valid SET -> ACK OK", ack_is(11, CONFIG_OK));
    rx_settings_t stored;
    result("Valid SET saved in NVS", rx_settings_load(&stored) == ESP_OK &&
           same_config(&stored, &example));
    result("GET after SET returns new configuration", get_config_is(12, &example));

    // 10. CONTROL com a configuração nova (valores calculados à mão no EXPLICACAO)
    send_control(SESSION + 1, 1, 16384, 16384, 0, CONTROL_MIN);
    result("Expo/S curves -> 1550/1375/2187/1500", pwm_is(1550, 1375, 2187, 1500));
    send_control(SESSION + 1, 2, 0, CONTROL_MAX, CONTROL_MAX, CONTROL_MIN);
    result("Mixing saturates (S3), S4 inverted -> 1500/1500/2500/500",
           pwm_is(1500, 1500, 2500, 500));

    // 11. SET repetido (mesma sequência): o mesmo ACK outra vez
    send_config(11, &example);
    result("Repeated SET -> same ACK, no change", ack_is(11, CONFIG_OK));

    // 12. SET inválido (centro = mínimo): ACK 1 e nada muda
    before = diag();
    rx_settings_t bad = example;
    bad.servos[2].center_us = bad.servos[2].min_us;
    send_config(13, &bad);
    result("Invalid SET -> ACK INVALID", ack_is(13, CONFIG_ERR_INVALID) &&
           diag().config_errors == before.config_errors + 1);
    result("Configuration unchanged after invalid SET", get_config_is(14, &example) &&
           rx_settings_load(&stored) == ESP_OK && same_config(&stored, &example));

    // 13. SET com campo que o decode recusa (tipo de curva 7): ACK 1 na mesma
    before = diag();
    protocol_packet_t set = { .header = { PROTOCOL_VERSION, PACKET_CONFIG_SET, 15, SESSION },
                              .payload.config = example };
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    size_t length;
    ESP_ERROR_CHECK(protocol_encode(&set, bytes, sizeof(bytes), &length));
    bytes[36] = 7;  // offset 36 = tipo da curva do Roll
    inject(bytes, length, ctx.peer_mac, esp_timer_get_time());
    result("Undecodable SET -> ACK INVALID", ack_is(15, CONFIG_ERR_INVALID) &&
           diag().invalid == before.invalid + 1 && get_config_is(16, &example));

    // 14. SET igual à configuração ativa, sequência nova: ACK OK
    send_config(17, &example);
    result("SET identical to active -> ACK OK", ack_is(17, CONFIG_OK));

    // 15. Failsafe: 150 ms ainda ligado; aos 250 ms servos ao centro
    before = diag();
    send_control(SESSION + 1, 3, CONTROL_MAX, 0, 0, CONTROL_MIN);
    bool moved = pwm_is(1900, 500, 1500, 1500);
    vTaskDelay(pdMS_TO_TICKS(140));
    bool still_connected = diag().link == RX_CONNECTED;
    vTaskDelay(pdMS_TO_TICKS(100));
    result("Still CONNECTED 150 ms after last CONTROL", moved && still_connected);
    result("FAILSAFE after 200 ms, servos centered", diag().link == RX_FAILSAFE &&
           pwm_is(1500, 1500, 1500, 1500) && diag().control_lost == before.control_lost + 1);

    // 16. Em failsafe: CONFIG não religa; CONTROL que chegou há 300 ms é ignorado
    send_config(18, NULL);
    get_reply(&reply);
    before = diag();
    protocol_packet_t late = {
        .header = { PROTOCOL_VERSION, PACKET_CONTROL, 4, SESSION + 1 },
        .payload.control.channels = { CONTROL_MAX, 0, 0, 0, CONTROL_MIN, CONTROL_MAX },
    };
    ESP_ERROR_CHECK(protocol_encode(&late, bytes, sizeof(bytes), &length));
    inject(bytes, length, ctx.peer_mac, esp_timer_get_time() - 300000);
    result("CONFIG and late CONTROL keep FAILSAFE", diag().link == RX_FAILSAFE &&
           pwm_is(1500, 1500, 1500, 1500) && diag().invalid == before.invalid + 1);

    // 17. CONTROL novo volta a ligar; tráfego CONFIG sozinho não evita o failsafe
    // (Yaw máximo também entra no S3 com coeficiente 500: 1500 + 16383*1000/32767 = 1999)
    send_control(SESSION + 1, 5, 0, 0, CONTROL_MAX, CONTROL_MIN);
    bool reconnected = diag().link == RX_CONNECTED && pwm_is(1500, 1500, 1999, 500);
    before = diag();
    for (uint16_t seq = 20; seq < 26; seq++) {     // 6 GET em ~300 ms
        send_config(seq, NULL);
        get_reply(&reply);
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    result("New CONTROL reconnects", reconnected);
    result("CONFIG traffic does not refresh failsafe", diag().link == RX_FAILSAFE &&
           diag().control_lost == before.control_lost + 1);

    // 18. Flaperons: Flaps OFF sem offset, ON a 30 %, saturação a 100 %.
    rx_settings_t flaperons = defaults;
    flaperons.mixing[0][CH_FLAPS] = 3 * MIX_SCALE / 10;
    flaperons.mixing[1][CH_FLAPS] = 3 * MIX_SCALE / 10;
    send_config(30, &flaperons);
    result("Flaperons configuration accepted", ack_is(30, CONFIG_OK));
    send_control(SESSION + 1, 6, 0, 0, 0, CONTROL_MIN);
    result("Flaps OFF: no offset", pwm_is(1500, 1500, 1500, 1500));
    send_control(SESSION + 1, 7, 0, 0, 0, CONTROL_MAX);
    result("Flaps ON: +30 percent", pwm_is(1799, 1799, 1500, 1500));
    send_control(SESSION + 1, 8, CONTROL_MAX, 0, 0, CONTROL_MAX);
    result("Roll + Flaps saturates at maximum", pwm_is(2500, 801, 1500, 1500));
    send_config(31, &example);
    result("Restore previous test config", ack_is(31, CONFIG_OK));

    rx_diagnostics_t d = diag();
    printf("\nCounters: received=%lu invalid=%lu drops=%lu lost=%lu config_errors=%lu rssi=%d\n",
           (unsigned long)d.received, (unsigned long)d.invalid, (unsigned long)d.queue_drops,
           (unsigned long)d.control_lost, (unsigned long)d.config_errors, (int)d.last_rssi);
    puts("---------------------------------------");
    printf("TEST RESULT: %s\n", all_passed ? "PASS" : "FAIL");
}
