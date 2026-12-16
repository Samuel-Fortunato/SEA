/*
 * task_actuation.c - task de atuação do RX (módulo do painel de superfícies).
 *
 * Responsabilidade (Diogo-tarefas.md, ponto 4; contratos-firmware.md):
 *   - Retirar da ctx->rx_queue os pacotes copiados pelo callback ESP-NOW (main.c),
 *     validar o MAC do TX e descodificar com protocol_decode().
 *   - CONTROL: curva -> mixing (1000 = 1) -> saturação -> inversão -> PWM
 *     assimétrico em torno do centro -> servo_set_us().
 *   - CONFIG_GET: responder CONFIG_RESPONSE com a configuração ativa.
 *   - CONFIG_SET: validar, gravar na NVS, só depois ativar e responder CONFIG_ACK
 *     (0 OK, 1 inválido, 2 erro NVS). Repetições do mesmo pedido recebem o mesmo
 *     ACK sem voltar a gravar; uma configuração igual à ativa não é regravada.
 *   - Failsafe: servos ao centro no arranque e quando passam 200 ms sem CONTROL
 *     válido e novo. Conta o timestamp de CHEGADA (rx_packet_t.received_us), e
 *     os pacotes CONFIG não renovam o prazo.
 *
 * Contrato com o resto do firmware (rx_runtime.h):
 *   - Argumento: rx_context_t* criado pelo main.c antes de criar a task, com
 *     rx_queue (RX_QUEUE_LEN elementos de sizeof(rx_packet_t)), peer_mac,
 *     config válida, diagnostics_lock inicializado e servos já com servo_init().
 *   - Esta task é a ÚNICA dona de ctx->config depois do arranque.
 *   - É a única que chama esp_now_send() no RX: um envio de cada vez. Depois de
 *     cada envio espera que o callback de envio (main.c) faça
 *     xTaskNotifyGive(ctx->actuation_task), com um timeout curto.
 *   - Atualiza ctx->diagnostics (link, pwm_us, received, invalid, control_lost,
 *     config_errors, last_rssi, last_control_us) em secções críticas curtas.
 *     queue_drops é contado pelo callback de receção (main.c).
 */
#include <string.h>         // memcmp
#include "esp_log.h"        // ESP_LOGI / ESP_LOGW / ESP_LOGE
#include "esp_now.h"        // esp_now_send
#include "esp_timer.h"      // esp_timer_get_time (tempo em us desde o arranque)
#include "servo.h"          // servo_set_us
#include "rx_settings.h"      // rx_settings_valid, rx_settings_save
#include "rx_runtime.h"      // rx_context_t, rx_packet_t, protocol.h, task_actuation()

/*
 * TAG
 * Etiqueta das mensagens de log desta task.
 */
static const char *TAG = "TASK_ACTUATION";

/*
 * FAILSAFE_TIMEOUT_US
 * Prazo do failsafe (FAILSAFE_TIMEOUT_MS = 200, em protocol.h) em microssegundos,
 * a mesma unidade de esp_timer_get_time() e de received_us.
 */
#define FAILSAFE_TIMEOUT_US ((int64_t)FAILSAFE_TIMEOUT_MS * 1000)

/*
 * SEND_DONE_TIMEOUT_MS
 * Tempo máximo à espera do callback de envio do ESP-NOW. Um envio demora
 * normalmente menos de 1-2 ms; não se espera mais para não atrasar o CONTROL.
 */
#define SEND_DONE_TIMEOUT_MS 20

/*
 * actuation_state_t
 * Estado interno da task (variável local da task, não é partilhada).
 *   ctx             - contexto partilhado do RX.
 *   link            - estado da ligação (RX_WAITING, RX_CONNECTED, RX_FAILSAFE).
 *   have_control    - true depois do primeiro CONTROL aceite.
 *   control_session - sessão do último CONTROL aceite (gerada no arranque do TX).
 *   control_seq     - sequência do último CONTROL aceite.
 *   last_control_us - instante de CHEGADA do último CONTROL aceite.
 *   have_set        - true depois do primeiro CONFIG_SET respondido.
 *   set_session     - sessão do último CONFIG_SET respondido.
 *   set_seq         - sequência do último CONFIG_SET respondido.
 *   set_status      - ACK enviado ao último CONFIG_SET (repetido se o TX reenviar).
 */
typedef struct {
    rx_context_t *ctx;
    rx_link_state_t link;
    bool have_control;
    uint32_t control_session;
    uint16_t control_seq;
    int64_t last_control_us;
    bool have_set;
    uint32_t set_session;
    uint16_t set_seq;
    config_status_t set_status;
} actuation_state_t;

/*
 * count
 * O que faz: soma 1 a um contador de ctx->diagnostics numa secção crítica curta
 *   (a task de diagnóstico lê a mesma estrutura).
 * Parâmetros:
 *   ctx     - contexto partilhado.
 *   counter - ponteiro para o campo a incrementar (ex.: &ctx->diagnostics.invalid).
 * Devolve: nada.
 */
static void count(rx_context_t *ctx, uint32_t *counter)
{
    taskENTER_CRITICAL(&ctx->diagnostics_lock);
    (*counter)++;
    taskEXIT_CRITICAL(&ctx->diagnostics_lock);
}

/*
 * publish
 * O que faz: copia para ctx->diagnostics o estado da ligação, os pulsos atuais
 *   e o instante do último CONTROL (secção crítica curta, sem logs lá dentro).
 * Parâmetros:
 *   st  - estado da task.
 *   pwm - pulsos aplicados aos SERVO_COUNT servos, em us.
 * Devolve: nada.
 */
static void publish(actuation_state_t *st, const uint16_t pwm[SERVO_COUNT])
{
    rx_context_t *ctx = st->ctx;
    taskENTER_CRITICAL(&ctx->diagnostics_lock);
    ctx->diagnostics.link = st->link;
    for (unsigned i = 0; i < SERVO_COUNT; i++)
        ctx->diagnostics.pwm_us[i] = pwm[i];
    ctx->diagnostics.last_control_us = st->last_control_us;
    taskEXIT_CRITICAL(&ctx->diagnostics_lock);
}

/*
 * apply_curve
 * O que faz: aplica a curva de um canal, em aritmética inteira (int64_t para os
 *   produtos cúbicos). Com M = CONTROL_MAX e a = intensidade/100:
 *     linear: y = x
 *     expo:   y = (1-a)x + a x³/M²
 *     S:      y = (1-a)x + a (3x - x³/M²)/2
 *   Todas passam por -M, 0 e M, por isso o resultado fica em [-M, M].
 * Parâmetros:
 *   x     - valor do canal, entre CONTROL_MIN e CONTROL_MAX.
 *   curve - curva do canal (validada por rx_settings_valid).
 * Devolve: valor do canal depois da curva.
 */
static int32_t apply_curve(int32_t x, const curve_config_t *curve)
{
    const int64_t m2 = (int64_t)CONTROL_MAX * CONTROL_MAX;  // M²
    const int64_t a = curve->intensity;                     // 0..100 (percentagem)
    const int64_t x64 = x;                                  // x em 64 bits
    const int64_t x3 = x64 * x64 * x64;                     // x³ (até ~3,5e13)

    switch (curve->type) {
    case CURVE_EXPONENTIAL:
        // ((100-a) x M² + a x³) / (100 M²)
        return (int32_t)(((100 - a) * x64 * m2 + a * x3) / (100 * m2));
    case CURVE_SIGMOID:
        // (2(100-a) x M² + a (3 x M² - x³)) / (200 M²)
        return (int32_t)((2 * (100 - a) * x64 * m2 + a * (3 * x64 * m2 - x3)) / (200 * m2));
    case CURVE_LINEAR:
    default:
        return x;
    }
}

/*
 * compute_pwm
 * O que faz: converte os 6 canais recebidos nos pulsos dos 4 servos, pela ordem
 *   do contrato: curva -> mixing -> saturação -> inversão -> PWM.
 * Parâmetros:
 *   config  - configuração ativa (válida).
 *   control - canais recebidos (Roll, Pitch, Yaw, AUX, Flaps, Gear).
 *   pwm     - [saída] pulso de cada servo, em us, sempre entre min_us e max_us.
 * Devolve: nada.
 * Passos:
 *   1. Curva de cada canal.
 *   2. Para cada servo: soma dos canais x coeficiente (int64_t), a dividir por
 *      MIX_SCALE (1000 = 1,0).
 *   3. Saturar em [-CONTROL_MAX, CONTROL_MAX].
 *   4. Inverter o sinal se o servo estiver invertido.
 *   5. PWM assimétrico: valores positivos vão do centro até max_us, negativos
 *      do centro até min_us (cada lado com a sua escala).
 */
static void compute_pwm(const rx_settings_t *config, const control_data_t *control,
                        uint16_t pwm[SERVO_COUNT])
{
    // 1.
    int32_t curved[CH_COUNT];   // canais depois da curva
    for (unsigned c = 0; c < CH_COUNT; c++) {
        // Flaps são um comando unipolar: recolhidos não introduzem offset.
        int32_t value = control->channels[c];
        if (c == CH_FLAPS && value == CONTROL_MIN)
            value = CONTROL_CENTER;
        curved[c] = apply_curve(value, &config->curves[c]);
    }

    for (unsigned s = 0; s < SERVO_COUNT; s++) {
        const servo_config_t *servo = &config->servos[s];  // limites do servo s

        // 2.
        int64_t sum = 0;    // soma ponderada (pode passar muito de CONTROL_MAX)
        for (unsigned c = 0; c < CH_COUNT; c++)
            sum += (int64_t)config->mixing[s][c] * curved[c];
        int64_t value = sum / MIX_SCALE;

        // 3.
        if (value > CONTROL_MAX)
            value = CONTROL_MAX;
        else if (value < CONTROL_MIN)
            value = CONTROL_MIN;

        // 4.
        if (servo->inverted)
            value = -value;

        // 5. (a divisão trunca para zero, por isso nunca sai de [min_us, max_us])
        int64_t pulse;      // pulso em us
        if (value >= 0)
            pulse = servo->center_us + value * (servo->max_us - servo->center_us) / CONTROL_MAX;
        else
            pulse = servo->center_us + value * (servo->center_us - servo->min_us) / CONTROL_MAX;
        pwm[s] = (uint16_t)pulse;
    }
}

/*
 * apply_pwm
 * O que faz: envia os pulsos para o driver servo e publica-os no diagnóstico.
 * Parâmetros:
 *   st  - estado da task.
 *   pwm - pulso de cada servo, em us.
 * Devolve: nada (um erro do driver é registado no log).
 */
static void apply_pwm(actuation_state_t *st, const uint16_t pwm[SERVO_COUNT])
{
    for (unsigned s = 0; s < SERVO_COUNT; s++) {
        esp_err_t err = servo_set_us(s, pwm[s]);
        if (err != ESP_OK)
            ESP_LOGE(TAG, "Servo %u: falha ao aplicar %u us (%s)", s + 1,
                     (unsigned)pwm[s], esp_err_to_name(err));
    }
    publish(st, pwm);
}

/*
 * center_servos
 * O que faz: põe todos os servos no centro da configuração ativa (failsafe).
 * Parâmetros:
 *   st - estado da task.
 * Devolve: nada.
 */
static void center_servos(actuation_state_t *st)
{
    uint16_t pwm[SERVO_COUNT];  // centros
    for (unsigned s = 0; s < SERVO_COUNT; s++)
        pwm[s] = st->ctx->config.servos[s].center_us;
    apply_pwm(st, pwm);
}

/*
 * same_config
 * O que faz: compara duas configurações campo a campo (sem memcmp, por causa
 *   do padding das structs).
 * Parâmetros:
 *   a, b - configurações a comparar.
 * Devolve: true se forem iguais.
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
 * send_packet
 * O que faz: serializa um pacote e envia-o ao TX, esperando pelo callback de
 *   envio (um único esp_now_send em voo no RX).
 * Parâmetros:
 *   ctx    - contexto (peer_mac e actuation_task).
 *   packet - pacote a enviar (RESPONSE ou ACK).
 * Devolve: ESP_OK se o Wi-Fi terminou o envio; erro de encode/esp_now_send;
 *   ESP_ERR_TIMEOUT se o callback de envio não chegou a tempo.
 * Nota: o resultado do Wi-Fi não é um ACK aplicacional; quem decide se o
 *   pedido correu bem é o TX, ao receber a resposta.
 */
static esp_err_t send_packet(rx_context_t *ctx, const protocol_packet_t *packet)
{
    uint8_t buffer[PROTOCOL_MAX_SIZE];  // bytes a enviar
    size_t length = 0;                  // número de bytes escritos pelo encode

    esp_err_t err = protocol_encode(packet, buffer, sizeof(buffer), &length);
    if (err != ESP_OK)
        return err;

    // Limpar uma notificação antiga (ex.: callback que chegou depois do timeout)
    ulTaskNotifyTake(pdTRUE, 0);

    err = esp_now_send(ctx->peer_mac, buffer, length);
    if (err != ESP_OK)
        return err;

    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SEND_DONE_TIMEOUT_MS)) == 0)
        return ESP_ERR_TIMEOUT;
    return ESP_OK;
}

/*
 * send_ack
 * O que faz: envia um CONFIG_ACK que repete a sessão/sequência do pedido.
 * Parâmetros:
 *   ctx      - contexto.
 *   session  - sessão do pedido.
 *   sequence - sequência do pedido.
 *   status   - CONFIG_OK, CONFIG_ERR_INVALID ou CONFIG_ERR_STORAGE.
 * Devolve: nada (falhas de envio vão para o log; o TX volta a tentar).
 */
static void send_ack(rx_context_t *ctx, uint32_t session, uint16_t sequence,
                     config_status_t status)
{
    protocol_packet_t ack = {
        .header = {
            .version = PROTOCOL_VERSION,
            .type = PACKET_CONFIG_ACK,
            .sequence = sequence,
            .session_id = session,
        },
        .payload.status = status,
    };
    esp_err_t err = send_packet(ctx, &ack);
    if (err != ESP_OK)
        ESP_LOGW(TAG, "Falha ao enviar CONFIG_ACK seq=%u: %s",
                 (unsigned)sequence, esp_err_to_name(err));
}

/*
 * enter_failsafe
 * O que faz: se a ligação estava ativa e passaram 200 ms desde a CHEGADA do
 *   último CONTROL aceite, centra os servos, muda para RX_FAILSAFE e conta
 *   uma perda de ligação (control_lost).
 * Parâmetros:
 *   st - estado da task.
 * Devolve: nada.
 */
static void enter_failsafe(actuation_state_t *st)
{
    if (st->link != RX_CONNECTED)
        return;
    if (esp_timer_get_time() - st->last_control_us < FAILSAFE_TIMEOUT_US)
        return;

    st->link = RX_FAILSAFE;
    center_servos(st);
    count(st->ctx, &st->ctx->diagnostics.control_lost);
    ESP_LOGW(TAG, "FAILSAFE: %d ms sem CONTROL valido; servos ao centro", FAILSAFE_TIMEOUT_MS);
}

/*
 * handle_control
 * O que faz: aplica um CONTROL se for novo e recente.
 * Parâmetros:
 *   st     - estado da task.
 *   rx     - pacote tal como chegou (para o instante de chegada).
 *   packet - pacote já descodificado.
 * Devolve: nada.
 * Passos:
 *   1. Rejeitar duplicados/antigos da mesma sessão (comparação modular da
 *      sequência: (int16_t)(nova - última) > 0). Uma sessão diferente (TX
 *      reiniciado) é aceite logo.
 *   2. Guardar sessão/sequência.
 *   3. Rejeitar pacotes que chegaram há 200 ms ou mais (ficaram na fila, por
 *      exemplo durante uma gravação na NVS): não podem renovar o prazo.
 *   4. Calcular e aplicar o PWM; ligação passa a RX_CONNECTED.
 */
static void handle_control(actuation_state_t *st, const rx_packet_t *rx,
                           const protocol_packet_t *packet)
{
    rx_context_t *ctx = st->ctx;
    const packet_header_t *h = &packet->header;

    // 1.
    if (st->have_control && h->session_id == st->control_session &&
            (int16_t)(h->sequence - st->control_seq) <= 0) {
        count(ctx, &ctx->diagnostics.invalid);
        return;
    }

    // 2.
    st->have_control = true;
    st->control_session = h->session_id;
    st->control_seq = h->sequence;

    // 3.
    if (esp_timer_get_time() - rx->received_us >= FAILSAFE_TIMEOUT_US) {
        count(ctx, &ctx->diagnostics.invalid);
        return;
    }

    // 4.
    uint16_t pwm[SERVO_COUNT];  // pulsos calculados
    compute_pwm(&ctx->config, &packet->payload.control, pwm);
    st->last_control_us = rx->received_us;
    if (st->link != RX_CONNECTED)
        ESP_LOGI(TAG, "Ligacao ativa (sessao 0x%08lx)", (unsigned long)h->session_id);
    st->link = RX_CONNECTED;
    apply_pwm(st, pwm);
}

/*
 * handle_get
 * O que faz: responde a um CONFIG_GET com a configuração ativa.
 * Parâmetros:
 *   st     - estado da task.
 *   packet - pedido descodificado (a resposta repete sessão e sequência).
 * Devolve: nada.
 */
static void handle_get(actuation_state_t *st, const protocol_packet_t *packet)
{
    protocol_packet_t response = {
        .header = packet->header,
        .payload.config = st->ctx->config,
    };
    response.header.type = PACKET_CONFIG_RESPONSE;

    esp_err_t err = send_packet(st->ctx, &response);
    if (err != ESP_OK)
        ESP_LOGW(TAG, "Falha ao enviar CONFIG_RESPONSE seq=%u: %s",
                 (unsigned)packet->header.sequence, esp_err_to_name(err));
}

/*
 * remember_set
 * O que faz: guarda sessão/sequência/estado do CONFIG_SET respondido, para
 *   repetir o mesmo ACK se o TX reenviar o mesmo pedido.
 * Parâmetros:
 *   st       - estado da task.
 *   session  - sessão do pedido.
 *   sequence - sequência do pedido.
 *   status   - ACK enviado.
 * Devolve: nada.
 */
static void remember_set(actuation_state_t *st, uint32_t session, uint16_t sequence,
                         config_status_t status)
{
    st->have_set = true;
    st->set_session = session;
    st->set_seq = sequence;
    st->set_status = status;
}

/*
 * handle_set
 * O que faz: trata um CONFIG_SET descodificado.
 * Parâmetros:
 *   st     - estado da task.
 *   packet - pedido descodificado.
 * Devolve: nada.
 * Passos:
 *   1. Mesmo pedido (sessão e sequência) do último SET: repetir o ACK, sem gravar.
 *   2. Configuração inválida (rx_settings_valid): ACK 1, nada muda.
 *   3. Igual à ativa: ACK 0 sem escrever na flash.
 *   4. Gravar na NVS; se falhar: ACK 2 e a configuração ativa não muda.
 *   5. Só depois de gravada passa a ser a ativa; ACK 0. Se a ligação não está
 *      ativa, os servos vão para os novos centros.
 */
static void handle_set(actuation_state_t *st, const protocol_packet_t *packet)
{
    rx_context_t *ctx = st->ctx;
    const packet_header_t *h = &packet->header;
    const rx_settings_t *requested = &packet->payload.config;
    config_status_t status;     // resposta a enviar

    // 1.
    if (st->have_set && h->session_id == st->set_session && h->sequence == st->set_seq) {
        send_ack(ctx, h->session_id, h->sequence, st->set_status);
        return;
    }

    if (!rx_settings_valid(requested)) {
        // 2.
        status = CONFIG_ERR_INVALID;
        count(ctx, &ctx->diagnostics.config_errors);
        ESP_LOGW(TAG, "CONFIG_SET seq=%u invalido; configuracao mantida", (unsigned)h->sequence);
    } else if (same_config(requested, &ctx->config)) {
        // 3.
        status = CONFIG_OK;
    } else {
        // 4.
        esp_err_t err = rx_settings_save(requested);
        if (err != ESP_OK) {
            status = CONFIG_ERR_STORAGE;
            count(ctx, &ctx->diagnostics.config_errors);
            ESP_LOGE(TAG, "CONFIG_SET seq=%u: erro NVS %s; configuracao mantida",
                     (unsigned)h->sequence, esp_err_to_name(err));
        } else {
            // 5.
            ctx->config = *requested;
            status = CONFIG_OK;
            ESP_LOGI(TAG, "CONFIG_SET seq=%u gravado e ativo", (unsigned)h->sequence);
            if (st->link != RX_CONNECTED)
                center_servos(st);
        }
    }

    remember_set(st, h->session_id, h->sequence, status);
    send_ack(ctx, h->session_id, h->sequence, status);
}

/*
 * read_u16_le / read_u32_le
 * O que fazem: leem um inteiro little-endian de um buffer (só para o cabeçalho
 *   de um CONFIG_SET que o protocol_decode recusou).
 * Parâmetros:
 *   p - ponteiro para o primeiro byte.
 * Devolvem: o valor lido.
 */
static uint16_t read_u16_le(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/*
 * handle_bad_set
 * O que faz: se um pacote recusado pelo decode tem o cabeçalho de um CONFIG_SET
 *   válido (versão, tipo e comprimento certos), responde CONFIG_ERR_INVALID
 *   para o TX não ficar à espera (Diogo-protocol.md, secção 2).
 * Parâmetros:
 *   st - estado da task.
 *   rx - pacote tal como chegou.
 * Devolve: nada.
 */
static void handle_bad_set(actuation_state_t *st, const rx_packet_t *rx)
{
    if (rx->length != PROTOCOL_CONFIG_SET_SIZE || rx->bytes[0] != PROTOCOL_VERSION ||
            rx->bytes[1] != PACKET_CONFIG_SET)
        return;

    uint16_t sequence = read_u16_le(&rx->bytes[2]);    // offset 2: sequência
    uint32_t session = read_u32_le(&rx->bytes[4]);     // offset 4: sessão

    count(st->ctx, &st->ctx->diagnostics.config_errors);
    remember_set(st, session, sequence, CONFIG_ERR_INVALID);
    send_ack(st->ctx, session, sequence, CONFIG_ERR_INVALID);
}

/*
 * handle_packet
 * O que faz: valida um pacote retirado da fila e chama o tratamento do tipo.
 * Parâmetros:
 *   st - estado da task.
 *   rx - pacote copiado pelo callback de receção.
 * Devolve: nada.
 * Passos:
 *   1. Contar como recebido.
 *   2. MAC de origem tem de ser o do TX (peer_mac); senão é inválido.
 *   3. Guardar o RSSI do TX.
 *   4. protocol_decode (versão, tipo, comprimento exato, enums e limites).
 *      Se falhar: inválido, e responder ACK 1 se for um SET reconhecível.
 *   5. Encaminhar por tipo. RESPONSE e ACK não são esperados no RX.
 */
static void handle_packet(actuation_state_t *st, const rx_packet_t *rx)
{
    rx_context_t *ctx = st->ctx;

    // 1.
    count(ctx, &ctx->diagnostics.received);

    // 2.
    if (memcmp(rx->mac, ctx->peer_mac, sizeof(ctx->peer_mac)) != 0) {
        count(ctx, &ctx->diagnostics.invalid);
        return;
    }

    // 3.
    taskENTER_CRITICAL(&ctx->diagnostics_lock);
    ctx->diagnostics.last_rssi = rx->rssi;
    taskEXIT_CRITICAL(&ctx->diagnostics_lock);

    // 4.
    protocol_packet_t packet;   // pacote descodificado
    if (protocol_decode(rx->bytes, rx->length, &packet) != ESP_OK) {
        count(ctx, &ctx->diagnostics.invalid);
        handle_bad_set(st, rx);
        return;
    }

    // 5.
    switch (packet.header.type) {
    case PACKET_CONTROL:
        handle_control(st, rx, &packet);
        break;
    case PACKET_CONFIG_GET:
        handle_get(st, &packet);
        break;
    case PACKET_CONFIG_SET:
        handle_set(st, &packet);
        break;
    default:
        count(ctx, &ctx->diagnostics.invalid);
        break;
    }
}

/*
 * task_actuation
 * O que faz: task do FreeRTOS da atuação do RX (ver descrição no topo).
 * Parâmetros:
 *   arg - ponteiro para o rx_context_t partilhado (passado em xTaskCreate).
 * Devolve: nada; nunca termina (só se apaga se o contexto estiver incompleto).
 * Passos:
 *   1. Validar o contexto e a fila.
 *   2. Arranque: estado RX_WAITING e servos ao centro.
 *   3. Ciclo: calcular quanto falta para o prazo do failsafe (só com a ligação
 *      ativa; caso contrário espera sem limite), esperar por um pacote até lá,
 *      tratá-lo e verificar o failsafe. Assim o failsafe acontece a tempo mesmo
 *      que só cheguem pacotes CONFIG.
 */
void task_actuation(void *arg)
{
    rx_context_t *ctx = (rx_context_t *)arg;

    // 1.
    if (ctx == NULL || ctx->rx_queue == NULL) {
        ESP_LOGE(TAG, "Contexto ou rx_queue nao inicializados; task terminada");
        vTaskDelete(NULL);
        return;
    }

    // 2.
    actuation_state_t st = { .ctx = ctx, .link = RX_WAITING };
    center_servos(&st);
    ESP_LOGI(TAG, "Servos ao centro; a espera de CONTROL");

    // 3.
    for (;;) {
        TickType_t wait = portMAX_DELAY;    // tempo máximo de espera na fila
        if (st.link == RX_CONNECTED) {
            int64_t left_us = st.last_control_us + FAILSAFE_TIMEOUT_US - esp_timer_get_time();
            // Arredondar para cima: acordar no prazo ou logo a seguir, nunca antes
            wait = left_us <= 0 ? 0 : pdMS_TO_TICKS((left_us + 999) / 1000);
        }

        rx_packet_t rx;                     // pacote retirado da fila
        if (xQueueReceive(ctx->rx_queue, &rx, wait) == pdTRUE)
            handle_packet(&st, &rx);

        enter_failsafe(&st);
    }
}
