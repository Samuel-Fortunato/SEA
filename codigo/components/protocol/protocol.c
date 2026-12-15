/**
 * @file protocol.c
 * @brief Serialização e desserialização explícita dos pacotes do protocolo v1
 *        (ESP-NOW entre o TX e o RX).
 *
 * Este componente faz apenas a conversão entre estruturas C (protocol_packet_t)
 * e a sequência de bytes que vai pelo ar. Não envia nem recebe nada, não usa
 * queues, NVS, callbacks ou tasks.
 *
 * Regras seguidas (ver documentacao/Diogo-protocol.md e contratos-firmware.md):
 *  - Todos os inteiros multibyte são escritos em little-endian (byte menos
 *    significativo primeiro), byte a byte, com shifts. Assim o formato não
 *    depende da arquitetura nem do compilador.
 *  - Nunca se faz memcpy de structs para o buffer, nunca se fazem casts de
 *    ponteiros (ex.: (uint16_t *)&buffer[2]) e nunca se usa sizeof(struct) como
 *    tamanho de pacote: as structs C podem ter padding, o formato no ar não tem.
 *  - Códigos de erro:
 *      ESP_ERR_INVALID_ARG   -> ponteiro NULL ou valor de campo inválido;
 *      ESP_ERR_INVALID_SIZE  -> comprimento recebido / capacidade incorretos;
 *      ESP_ERR_NOT_SUPPORTED -> versão ou tipo de pacote desconhecido.
 *    O chamador só pode usar o resultado (buffer / pacote) se receber ESP_OK.
 *
 * Formato v1 (offsets em bytes):
 *   Cabeçalho (8 B): [0] version u8 | [1] type u8 | [2] sequence u16 | [4] session_id u32
 *   CONTROL         (20 B): [8]  6 x i16 (Roll, Pitch, Yaw, AUX, Flaps, Gear)
 *   CONFIG_GET      ( 8 B): sem payload
 *   CONFIG_RESPONSE (96 B): configuração RX (ver abaixo)
 *   CONFIG_SET      (96 B): configuração RX (ver abaixo)
 *   CONFIG_ACK      ( 9 B): [8] status u8 (0 OK, 1 inválido, 2 erro NVS)
 *
 *   Configuração RX:
 *     [8..35]  4 servos x 7 B: min_us u16, center_us u16, max_us u16, inverted u8
 *     [36..47] 6 curvas x 2 B: type u8, intensity u8
 *     [48..95] 24 coeficientes de mixing i16, servo 1 (6 canais), servo 2, 3, 4
 */

#include "protocol.h"

#include <string.h> /* memset: só para limpar a struct temporária do decode */

/* ------------------------------------------------------------------------- */
/* Constantes internas do formato (offsets e tamanhos no ar)                  */
/* ------------------------------------------------------------------------- */

/* Offsets dos campos do cabeçalho. */
#define OFF_VERSION   0 /* versão do protocolo, u8 */
#define OFF_TYPE      1 /* tipo de pacote (packet_type_t), u8 */
#define OFF_SEQUENCE  2 /* número de sequência, u16 LE */
#define OFF_SESSION   4 /* identificador de sessão, u32 LE */

/* Offset onde começa o payload (logo a seguir ao cabeçalho). */
#define OFF_PAYLOAD   PROTOCOL_HEADER_SIZE

/* Tamanho de cada bloco da configuração RX no ar. */
#define WIRE_SERVO_SIZE   7 /* min u16 + center u16 + max u16 + inverted u8 */
#define WIRE_CURVE_SIZE   2 /* type u8 + intensity u8 */
#define WIRE_MIX_SIZE     2 /* um coeficiente i16 */

/* Offsets dos três blocos da configuração RX. */
#define OFF_CFG_SERVOS  OFF_PAYLOAD                                    /* 8  */
#define OFF_CFG_CURVES  (OFF_CFG_SERVOS + SERVO_COUNT * WIRE_SERVO_SIZE) /* 36 */
#define OFF_CFG_MIXING  (OFF_CFG_CURVES + CH_COUNT * WIRE_CURVE_SIZE)    /* 48 */
#define OFF_CFG_END     (OFF_CFG_MIXING + SERVO_COUNT * CH_COUNT * WIRE_MIX_SIZE) /* 96 */

/* Verificações em tempo de compilação: se alguém mudar SERVO_COUNT, CH_COUNT
 * ou os tamanhos em protocol.h, a compilação falha em vez de gerar pacotes
 * com tamanho errado. */
static_assert(OFF_CFG_CURVES == 36, "offset das curvas deve ser 36");
static_assert(OFF_CFG_MIXING == 48, "offset do mixing deve ser 48");
static_assert(OFF_CFG_END == PROTOCOL_CONFIG_SET_SIZE, "CONFIG_SET deve ter 96 B");
static_assert(OFF_CFG_END == PROTOCOL_CONFIG_RESPONSE_SIZE, "CONFIG_RESPONSE deve ter 96 B");
static_assert(OFF_PAYLOAD + CH_COUNT * 2 == PROTOCOL_CONTROL_SIZE, "CONTROL deve ter 20 B");
static_assert(OFF_PAYLOAD + 1 == PROTOCOL_CONFIG_ACK_SIZE, "CONFIG_ACK deve ter 9 B");
static_assert(OFF_PAYLOAD == PROTOCOL_CONFIG_GET_SIZE, "CONFIG_GET deve ter 8 B");

/* ------------------------------------------------------------------------- */
/* Funções auxiliares de escrita (little-endian)                              */
/* ------------------------------------------------------------------------- */

/**
 * @brief Escreve um byte sem sinal na posição indicada.
 *
 * @param buf    Buffer de destino (o chamador já garantiu que há espaço).
 * @param offset Posição (índice) onde escrever.
 * @param value  Valor a escrever.
 */
static void write_u8(uint8_t *buf, size_t offset, uint8_t value)
{
    buf[offset] = value;
}

/**
 * @brief Escreve um inteiro de 16 bits sem sinal em little-endian.
 *
 * Passos: o byte baixo (bits 0..7) vai para offset, o byte alto (bits 8..15)
 * vai para offset + 1.
 *
 * @param buf    Buffer de destino.
 * @param offset Posição do primeiro byte.
 * @param value  Valor a escrever.
 */
static void write_u16(uint8_t *buf, size_t offset, uint16_t value)
{
    buf[offset]     = (uint8_t)(value & 0xFFu);        /* byte menos significativo */
    buf[offset + 1] = (uint8_t)((value >> 8) & 0xFFu); /* byte mais significativo */
}

/**
 * @brief Escreve um inteiro de 32 bits sem sinal em little-endian.
 *
 * Passos: escreve os 4 bytes do menos para o mais significativo.
 *
 * @param buf    Buffer de destino.
 * @param offset Posição do primeiro byte.
 * @param value  Valor a escrever.
 */
static void write_u32(uint8_t *buf, size_t offset, uint32_t value)
{
    buf[offset]     = (uint8_t)(value & 0xFFu);
    buf[offset + 1] = (uint8_t)((value >> 8) & 0xFFu);
    buf[offset + 2] = (uint8_t)((value >> 16) & 0xFFu);
    buf[offset + 3] = (uint8_t)((value >> 24) & 0xFFu);
}

/**
 * @brief Escreve um inteiro de 16 bits COM sinal em little-endian.
 *
 * O valor é convertido para uint16_t, o que dá o padrão de bits em
 * complemento para dois (ex.: -1 -> 0xFFFF, -32768 -> 0x8000). Esta conversão
 * de com sinal para sem sinal está bem definida em C (é módulo 2^16).
 *
 * @param buf    Buffer de destino.
 * @param offset Posição do primeiro byte.
 * @param value  Valor a escrever.
 */
static void write_i16(uint8_t *buf, size_t offset, int16_t value)
{
    write_u16(buf, offset, (uint16_t)value);
}

/* ------------------------------------------------------------------------- */
/* Funções auxiliares de leitura (little-endian)                              */
/* ------------------------------------------------------------------------- */

/**
 * @brief Lê um byte sem sinal.
 *
 * @param buf    Buffer de origem (o chamador já verificou o comprimento).
 * @param offset Posição do byte.
 * @return O byte lido.
 */
static uint8_t read_u8(const uint8_t *buf, size_t offset)
{
    return buf[offset];
}

/**
 * @brief Lê um inteiro de 16 bits sem sinal em little-endian.
 *
 * @param buf    Buffer de origem.
 * @param offset Posição do primeiro byte (o menos significativo).
 * @return O valor reconstruído: buf[offset] | buf[offset+1] << 8.
 */
static uint16_t read_u16(const uint8_t *buf, size_t offset)
{
    return (uint16_t)((uint16_t)buf[offset] | ((uint16_t)buf[offset + 1] << 8));
}

/**
 * @brief Lê um inteiro de 32 bits sem sinal em little-endian.
 *
 * Cada byte é primeiro convertido para uint32_t antes do shift, para que o
 * shift de 24 bits não seja feito sobre um int (evita comportamento indefinido).
 *
 * @param buf    Buffer de origem.
 * @param offset Posição do primeiro byte.
 * @return O valor reconstruído.
 */
static uint32_t read_u32(const uint8_t *buf, size_t offset)
{
    return (uint32_t)buf[offset]
         | ((uint32_t)buf[offset + 1] << 8)
         | ((uint32_t)buf[offset + 2] << 16)
         | ((uint32_t)buf[offset + 3] << 24);
}

/**
 * @brief Lê um inteiro de 16 bits COM sinal em little-endian.
 *
 * Passos: lê o padrão de 16 bits como uint16_t; se o bit 15 (sinal) estiver a
 * 1, o número é negativo e vale (padrão - 65536). Esta forma é portável e não
 * depende de conversões definidas pela implementação.
 *
 * @param buf    Buffer de origem.
 * @param offset Posição do primeiro byte.
 * @return O valor com sinal (-32768..32767).
 */
static int16_t read_i16(const uint8_t *buf, size_t offset)
{
    uint16_t raw = read_u16(buf, offset); /* padrão de bits tal como veio */
    int32_t value = (raw >= 0x8000u) ? ((int32_t)raw - 65536) : (int32_t)raw;
    return (int16_t)value; /* value está sempre em -32768..32767 */
}

/* ------------------------------------------------------------------------- */
/* Funções auxiliares de tamanho e validação                                  */
/* ------------------------------------------------------------------------- */

/**
 * @brief Devolve o comprimento total (cabeçalho + payload) de um tipo de pacote.
 *
 * @param type Tipo de pacote (valor do byte 1 do cabeçalho).
 * @param size [out] Comprimento total em bytes, só escrito se o tipo for conhecido.
 * @return true se o tipo for conhecido, false caso contrário.
 */
static bool packet_size_for_type(uint8_t type, size_t *size)
{
    switch (type) {
    case PACKET_CONTROL:         *size = PROTOCOL_CONTROL_SIZE;         return true;
    case PACKET_CONFIG_GET:      *size = PROTOCOL_CONFIG_GET_SIZE;      return true;
    case PACKET_CONFIG_RESPONSE: *size = PROTOCOL_CONFIG_RESPONSE_SIZE; return true;
    case PACKET_CONFIG_SET:      *size = PROTOCOL_CONFIG_SET_SIZE;      return true;
    case PACKET_CONFIG_ACK:      *size = PROTOCOL_CONFIG_ACK_SIZE;      return true;
    default:                     return false;
    }
}

/**
 * @brief Verifica um pacote CONTROL: canais no intervalo e Flaps/Gear nos extremos.
 *
 * - Roll, Pitch, Yaw e AUX têm de estar em [CONTROL_MIN, CONTROL_MAX].
 * - Flaps e Gear são comandos ligado/desligado: só podem valer CONTROL_MIN
 *   (desligado) ou CONTROL_MAX (ligado); valores intermédios são inválidos.
 *
 * @param control Dados de controlo a verificar.
 * @return true se todos os canais forem válidos.
 */
static bool control_data_valid(const control_data_t *control)
{
    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        /* int32_t porque CONTROL_MIN/MAX são definidos como int32_t. */
        int32_t value = control->channels[ch];

        if (ch == CH_FLAPS || ch == CH_GEAR) {
            if (value != CONTROL_MIN && value != CONTROL_MAX) {
                return false; /* Flaps/Gear intermédio */
            }
        } else if (value < CONTROL_MIN || value > CONTROL_MAX) {
            return false; /* canal proporcional fora do intervalo */
        }
    }
    return true;
}

/**
 * @brief Verifica se um tipo de curva (byte) é um valor conhecido de curve_type_t.
 *
 * @param type Valor a verificar.
 * @return true para CURVE_LINEAR, CURVE_EXPONENTIAL ou CURVE_SIGMOID.
 */
static bool curve_type_valid(uint8_t type)
{
    return type == CURVE_LINEAR || type == CURVE_EXPONENTIAL || type == CURVE_SIGMOID;
}

/**
 * @brief Verifica os campos da configuração RX que a serialização consegue
 *        validar: tipo de curva conhecido e intensidade 0..100.
 *
 * A validação física/semântica (min < centro < max, limites seguros, ...)
 * NÃO é feita aqui; pertence a rx_settings_valid() no firmware RX. O campo
 * inverted é bool, por isso no encode só pode valer false/true.
 *
 * @param config Configuração a verificar.
 * @return true se todos os campos forem representáveis no formato v1.
 */
static bool config_wire_valid(const rx_settings_t *config)
{
    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        if (!curve_type_valid((uint8_t)config->curves[ch].type)) {
            return false; /* enum de curva desconhecido */
        }
        if (config->curves[ch].intensity > 100) {
            return false; /* intensidade é uma percentagem 0..100 */
        }
    }
    return true;
}

/**
 * @brief Verifica se o estado de um ACK é um valor conhecido de config_status_t.
 *
 * @param status Valor a verificar.
 * @return true para CONFIG_OK, CONFIG_ERR_INVALID ou CONFIG_ERR_STORAGE.
 */
static bool config_status_valid(uint8_t status)
{
    return status == CONFIG_OK || status == CONFIG_ERR_INVALID || status == CONFIG_ERR_STORAGE;
}

/* ------------------------------------------------------------------------- */
/* Payload da configuração RX                                                 */
/* ------------------------------------------------------------------------- */

/**
 * @brief Escreve a configuração RX (offsets 8..95) no buffer.
 *
 * Passos:
 *  1. Para cada servo i: min_us, center_us, max_us (u16) e inverted (u8 0/1)
 *     a partir do offset 8 + 7*i.
 *  2. Para cada canal c: tipo (u8) e intensidade (u8) a partir de 36 + 2*c.
 *  3. Para cada servo s e canal c: coeficiente i16 a partir de
 *     48 + 2*(s*CH_COUNT + c), ou seja primeiro os 6 canais do servo 1, depois
 *     do servo 2, etc.
 *
 * @param buf    Buffer de destino com pelo menos 96 bytes (já verificado).
 * @param config Configuração a escrever (já validada).
 */
static void encode_config(uint8_t *buf, const rx_settings_t *config)
{
    for (size_t i = 0; i < SERVO_COUNT; i++) {
        size_t off = OFF_CFG_SERVOS + i * WIRE_SERVO_SIZE; /* início do servo i */
        const servo_config_t *servo = &config->servos[i];
        write_u16(buf, off + 0, servo->min_us);
        write_u16(buf, off + 2, servo->center_us);
        write_u16(buf, off + 4, servo->max_us);
        write_u8(buf, off + 6, servo->inverted ? 1u : 0u);
    }

    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        size_t off = OFF_CFG_CURVES + ch * WIRE_CURVE_SIZE; /* início da curva ch */
        write_u8(buf, off + 0, (uint8_t)config->curves[ch].type);
        write_u8(buf, off + 1, config->curves[ch].intensity);
    }

    for (size_t s = 0; s < SERVO_COUNT; s++) {
        for (size_t ch = 0; ch < CH_COUNT; ch++) {
            size_t index = s * CH_COUNT + ch; /* posição linear 0..23 */
            write_i16(buf, OFF_CFG_MIXING + index * WIRE_MIX_SIZE, config->mixing[s][ch]);
        }
    }
}

/**
 * @brief Lê e valida a configuração RX (offsets 8..95) do buffer.
 *
 * Valida, ANTES de converter para os tipos C, que:
 *  - inverted é 0 ou 1 (não se pode guardar 2 num bool sem perder informação);
 *  - o tipo de curva é um valor conhecido do enum;
 *  - a intensidade está em 0..100.
 * Os coeficientes de mixing aceitam qualquer valor i16.
 *
 * @param buf    Buffer com pelo menos 96 bytes (comprimento já verificado).
 * @param config [out] Configuração descodificada (só é válida se devolver true).
 * @return true se todos os campos forem válidos.
 */
static bool decode_config(const uint8_t *buf, rx_settings_t *config)
{
    for (size_t i = 0; i < SERVO_COUNT; i++) {
        size_t off = OFF_CFG_SERVOS + i * WIRE_SERVO_SIZE;
        uint8_t inverted = read_u8(buf, off + 6); /* byte cru, ainda por validar */
        if (inverted > 1) {
            return false; /* booleano inválido */
        }
        config->servos[i].min_us    = read_u16(buf, off + 0);
        config->servos[i].center_us = read_u16(buf, off + 2);
        config->servos[i].max_us    = read_u16(buf, off + 4);
        config->servos[i].inverted  = (inverted == 1);
    }

    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        size_t off = OFF_CFG_CURVES + ch * WIRE_CURVE_SIZE;
        uint8_t type = read_u8(buf, off + 0);      /* tipo cru */
        uint8_t intensity = read_u8(buf, off + 1); /* intensidade crua */
        if (!curve_type_valid(type) || intensity > 100) {
            return false;
        }
        config->curves[ch].type = (curve_type_t)type;
        config->curves[ch].intensity = intensity;
    }

    for (size_t s = 0; s < SERVO_COUNT; s++) {
        for (size_t ch = 0; ch < CH_COUNT; ch++) {
            size_t index = s * CH_COUNT + ch;
            config->mixing[s][ch] = read_i16(buf, OFF_CFG_MIXING + index * WIRE_MIX_SIZE);
        }
    }
    return true;
}

/* ------------------------------------------------------------------------- */
/* API pública                                                                */
/* ------------------------------------------------------------------------- */

/**
 * @brief Converte um pacote (struct C) para bytes no formato v1.
 *
 * Passos:
 *  1. Verifica ponteiros (packet, buffer, written).
 *  2. Verifica a versão (tem de ser PROTOCOL_VERSION) e o tipo (tem de ser
 *     conhecido) e obtém o tamanho total do pacote.
 *  3. Verifica os valores do payload (CONTROL, configuração ou estado do ACK).
 *  4. Verifica se a capacidade do buffer chega para o pacote inteiro.
 *  5. Só depois de tudo validado escreve o cabeçalho e o payload, por isso em
 *     caso de erro o buffer não é alterado e nunca se escreve além de capacity.
 *  6. Escreve o tamanho em *written e devolve ESP_OK.
 *
 * @param packet   Pacote a codificar.
 * @param buffer   Buffer de saída.
 * @param capacity Tamanho do buffer de saída em bytes.
 * @param written  [out] Número de bytes escritos (só em caso de sucesso; em
 *                 caso de erro fica a 0 se o ponteiro não for NULL).
 * @return ESP_OK; ESP_ERR_INVALID_ARG (NULL ou valor inválido);
 *         ESP_ERR_NOT_SUPPORTED (versão/tipo desconhecido);
 *         ESP_ERR_INVALID_SIZE (capacidade insuficiente).
 */
esp_err_t protocol_encode(const protocol_packet_t *packet, uint8_t *buffer,
                          size_t capacity, size_t *written)
{
    /* 1. Argumentos */
    if (packet == NULL || buffer == NULL || written == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *written = 0; /* valor seguro enquanto não houver sucesso */

    /* 2. Versão e tipo */
    if (packet->header.version != PROTOCOL_VERSION) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    size_t size = 0; /* tamanho total do pacote no ar */
    if (!packet_size_for_type((uint8_t)packet->header.type, &size)) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    /* 3. Valores do payload */
    switch (packet->header.type) {
    case PACKET_CONTROL:
        if (!control_data_valid(&packet->payload.control)) {
            return ESP_ERR_INVALID_ARG;
        }
        break;
    case PACKET_CONFIG_RESPONSE:
    case PACKET_CONFIG_SET:
        if (!config_wire_valid(&packet->payload.config)) {
            return ESP_ERR_INVALID_ARG;
        }
        break;
    case PACKET_CONFIG_ACK:
        if (!config_status_valid((uint8_t)packet->payload.status)) {
            return ESP_ERR_INVALID_ARG;
        }
        break;
    default: /* PACKET_CONFIG_GET: sem payload, nada a validar */
        break;
    }

    /* 4. Espaço disponível */
    if (capacity < size) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* 5a. Cabeçalho */
    write_u8(buffer, OFF_VERSION, packet->header.version);
    write_u8(buffer, OFF_TYPE, (uint8_t)packet->header.type);
    write_u16(buffer, OFF_SEQUENCE, packet->header.sequence);
    write_u32(buffer, OFF_SESSION, packet->header.session_id);

    /* 5b. Payload */
    switch (packet->header.type) {
    case PACKET_CONTROL:
        for (size_t ch = 0; ch < CH_COUNT; ch++) {
            write_i16(buffer, OFF_PAYLOAD + ch * 2, packet->payload.control.channels[ch]);
        }
        break;
    case PACKET_CONFIG_RESPONSE:
    case PACKET_CONFIG_SET:
        encode_config(buffer, &packet->payload.config);
        break;
    case PACKET_CONFIG_ACK:
        write_u8(buffer, OFF_PAYLOAD, (uint8_t)packet->payload.status);
        break;
    default: /* PACKET_CONFIG_GET */
        break;
    }

    /* 6. Sucesso */
    *written = size;
    return ESP_OK;
}

/**
 * @brief Converte bytes recebidos (formato v1) para um pacote (struct C).
 *
 * Passos:
 *  1. Verifica ponteiros (buffer, packet).
 *  2. Verifica que há pelo menos um cabeçalho completo ANTES de ler qualquer byte.
 *  3. Lê e valida a versão e o tipo; obtém o comprimento esperado.
 *  4. Exige comprimento EXATO (nem curto nem excessivo).
 *  5. Descodifica o payload para uma struct temporária e valida os valores
 *     (canais CONTROL, enums/booleanos/intensidade da configuração, estado ACK).
 *  6. Só em caso de sucesso copia a struct temporária para *packet; em caso de
 *     erro *packet não é alterado.
 *
 * @param buffer Bytes recebidos.
 * @param length Número de bytes recebidos.
 * @param packet [out] Pacote descodificado (só válido se devolver ESP_OK).
 * @return ESP_OK; ESP_ERR_INVALID_ARG (NULL ou valor inválido);
 *         ESP_ERR_INVALID_SIZE (comprimento errado);
 *         ESP_ERR_NOT_SUPPORTED (versão/tipo desconhecido).
 */
esp_err_t protocol_decode(const uint8_t *buffer, size_t length,
                          protocol_packet_t *packet)
{
    /* 1. Argumentos */
    if (buffer == NULL || packet == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 2. Comprimento mínimo antes de ler */
    if (length < PROTOCOL_HEADER_SIZE) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* 3. Versão e tipo */
    uint8_t version = read_u8(buffer, OFF_VERSION); /* byte 0 */
    uint8_t type = read_u8(buffer, OFF_TYPE);       /* byte 1 */
    if (version != PROTOCOL_VERSION) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    size_t expected = 0; /* comprimento total para este tipo */
    if (!packet_size_for_type(type, &expected)) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    /* 4. Comprimento exato */
    if (length != expected) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* 5. Descodificação para uma struct temporária, limpa para que os bytes
     *    de padding e os membros não usados da union fiquem a zero. */
    protocol_packet_t decoded;
    memset(&decoded, 0, sizeof(decoded));

    decoded.header.version = version;
    decoded.header.type = (packet_type_t)type;
    decoded.header.sequence = read_u16(buffer, OFF_SEQUENCE);
    decoded.header.session_id = read_u32(buffer, OFF_SESSION);

    switch (decoded.header.type) {
    case PACKET_CONTROL:
        for (size_t ch = 0; ch < CH_COUNT; ch++) {
            decoded.payload.control.channels[ch] = read_i16(buffer, OFF_PAYLOAD + ch * 2);
        }
        if (!control_data_valid(&decoded.payload.control)) {
            return ESP_ERR_INVALID_ARG;
        }
        break;
    case PACKET_CONFIG_RESPONSE:
    case PACKET_CONFIG_SET:
        if (!decode_config(buffer, &decoded.payload.config)) {
            return ESP_ERR_INVALID_ARG;
        }
        break;
    case PACKET_CONFIG_ACK: {
        uint8_t status = read_u8(buffer, OFF_PAYLOAD); /* estado cru */
        if (!config_status_valid(status)) {
            return ESP_ERR_INVALID_ARG;
        }
        decoded.payload.status = (config_status_t)status;
        break;
    }
    default: /* PACKET_CONFIG_GET: sem payload */
        break;
    }

    /* 6. Sucesso: entregar o resultado ao chamador */
    *packet = decoded;
    return ESP_OK;
}
