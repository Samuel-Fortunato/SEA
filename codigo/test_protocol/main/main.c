/**
 * @file main.c
 * @brief Testes unitários (Unity) do componente protocol (protocol.c).
 *
 * Corre diretamente na placa ESP32-C6: app_main() executa todos os testes entre
 * UNITY_BEGIN() e UNITY_END() e o Unity imprime o resultado na consola série.
 * Não usa Wi-Fi, ESP-NOW, servos nem um segundo ESP32: cada teste chama
 * protocol_encode()/protocol_decode() diretamente.
 *
 * Regra importante (documentacao/Diogo-protocol.md): os vetores esperados são
 * escritos à mão (byte a byte), NUNCA gerados com o próprio protocol_encode().
 * Se o encode e o decode tivessem o mesmo erro (ex.: ordem dos bytes trocada
 * nos dois), um teste de ida-e-volta passaria; comparar com um vetor
 * independente apanha esse erro.
 *
 * Os valores de configuração são todos diferentes entre servos/canais para que
 * uma troca de ordem (servo 1 <-> servo 2, canal Roll <-> Pitch, ...) seja
 * detetada.
 */

#include "protocol.h"
#include "unity.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* Fixtures do Unity                                                          */
/* ------------------------------------------------------------------------- */

/** @brief Chamada pelo Unity antes de cada teste (não há nada a preparar). */
void setUp(void) {}

/** @brief Chamada pelo Unity depois de cada teste (não há nada a limpar). */
void tearDown(void) {}

/* ------------------------------------------------------------------------- */
/* Vetores conhecidos (escritos à mão / calculados fora do protocol.c)        */
/* ------------------------------------------------------------------------- */

/**
 * Vetor CONTROL do documento Diogo-protocol.md:
 * versão 1, tipo 1, sequência 0x1234, sessão 0x12345678,
 * canais [32767, -32767, 0, -100, -32767, 32767].
 */
static const uint8_t CONTROL_VECTOR[PROTOCOL_CONTROL_SIZE] = {
    0x01, 0x01,             /* versão 1, tipo CONTROL */
    0x34, 0x12,             /* sequência 0x1234 (LE) */
    0x78, 0x56, 0x34, 0x12, /* sessão 0x12345678 (LE) */
    0xFF, 0x7F,             /* Roll   =  32767 */
    0x01, 0x80,             /* Pitch  = -32767 */
    0x00, 0x00,             /* Yaw    =      0 */
    0x9C, 0xFF,             /* AUX    =   -100 */
    0x01, 0x80,             /* Flaps  = -32767 (desligado) */
    0xFF, 0x7F,             /* Gear   =  32767 (ligado) */
};

/** Canais correspondentes ao CONTROL_VECTOR, na ordem Roll..Gear. */
static const int16_t CONTROL_VECTOR_CHANNELS[CH_COUNT] = {
    32767, -32767, 0, -100, -32767, 32767
};

/**
 * Vetor CONFIG_SET (tipo 4), sequência 0xABCD, sessão 0xDEADBEEF, com a
 * configuração de make_test_config(). Calculado fora do protocol.c (com
 * Python struct.pack('<...')). O vetor CONFIG_RESPONSE é igual exceto o
 * byte 1 (tipo 3).
 */
static const uint8_t CONFIG_SET_VECTOR[PROTOCOL_CONFIG_SET_SIZE] = {
    /* Cabeçalho: versão 1, tipo 4, seq 0xABCD, sessão 0xDEADBEEF */
    0x01, 0x04, 0xCD, 0xAB, 0xEF, 0xBE, 0xAD, 0xDE,
    /* Servo 1: min 1000, centro 1500, max 2000, inverted 0 */
    0xE8, 0x03, 0xDC, 0x05, 0xD0, 0x07, 0x00,
    /* Servo 2: min 1010, centro 1510, max 1990, inverted 1 */
    0xF2, 0x03, 0xE6, 0x05, 0xC6, 0x07, 0x01,
    /* Servo 3: min 1020, centro 1520, max 1980, inverted 0 */
    0xFC, 0x03, 0xF0, 0x05, 0xBC, 0x07, 0x00,
    /* Servo 4: min 1030, centro 1530, max 1970, inverted 1 */
    0x06, 0x04, 0xFA, 0x05, 0xB2, 0x07, 0x01,
    /* Curvas (tipo, intensidade): Roll (0,0) Pitch (1,25) Yaw (2,50)
     * AUX (1,75) Flaps (0,100) Gear (2,10) */
    0x00, 0x00, 0x01, 0x19, 0x02, 0x32, 0x01, 0x4B, 0x00, 0x64, 0x02, 0x0A,
    /* Mixing servo 1: 1000, -1000, 0, 1, -1, 32767 (INT16_MAX) */
    0xE8, 0x03, 0x18, 0xFC, 0x00, 0x00, 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0x7F,
    /* Mixing servo 2: -32768 (INT16_MIN), 500, -500, 2, -2, 100 */
    0x00, 0x80, 0xF4, 0x01, 0x0C, 0xFE, 0x02, 0x00, 0xFE, 0xFF, 0x64, 0x00,
    /* Mixing servo 3: 258, -258, 7, -7, 999, -999 */
    0x02, 0x01, 0xFE, 0xFE, 0x07, 0x00, 0xF9, 0xFF, 0xE7, 0x03, 0x19, 0xFC,
    /* Mixing servo 4: 1234, -1234, 4321, -4321, 12, -12 */
    0xD2, 0x04, 0x2E, 0xFB, 0xE1, 0x10, 0x1F, 0xEF, 0x0C, 0x00, 0xF4, 0xFF,
};

/* Offsets usados nos testes de pacotes inválidos (posição de campos no vetor). */
#define TEST_OFF_SERVO1_INVERTED 14 /* 8 + 6 */
#define TEST_OFF_CURVE1_TYPE     36
#define TEST_OFF_CURVE1_INTENS   37
#define TEST_OFF_CURVE6_INTENS   47 /* 36 + 2*5 + 1 */

/* Byte usado como sentinela para detetar escritas fora do buffer. */
#define SENTINEL 0xA5

/* ------------------------------------------------------------------------- */
/* Funções auxiliares dos testes                                              */
/* ------------------------------------------------------------------------- */

/**
 * @brief Preenche um cabeçalho.
 *
 * @param header   Cabeçalho a preencher.
 * @param type     Tipo de pacote.
 * @param sequence Número de sequência.
 * @param session  Identificador de sessão.
 */
static void set_header(packet_header_t *header, packet_type_t type,
                       uint16_t sequence, uint32_t session)
{
    header->version = PROTOCOL_VERSION;
    header->type = type;
    header->sequence = sequence;
    header->session_id = session;
}

/**
 * @brief Constrói a configuração RX de teste que corresponde a CONFIG_SET_VECTOR.
 *
 * @param config [out] Configuração preenchida.
 */
static void make_test_config(rx_settings_t *config)
{
    /* Valores de cada servo: {min, centro, max, invertido}. */
    static const uint16_t servo_values[SERVO_COUNT][3] = {
        {1000, 1500, 2000}, {1010, 1510, 1990}, {1020, 1520, 1980}, {1030, 1530, 1970},
    };
    static const bool servo_inverted[SERVO_COUNT] = {false, true, false, true};
    /* Curvas por canal: {tipo, intensidade}. */
    static const uint8_t curve_values[CH_COUNT][2] = {
        {CURVE_LINEAR, 0}, {CURVE_EXPONENTIAL, 25}, {CURVE_SIGMOID, 50},
        {CURVE_EXPONENTIAL, 75}, {CURVE_LINEAR, 100}, {CURVE_SIGMOID, 10},
    };
    /* Matriz de mixing 4 servos x 6 canais (inclui negativos e limites i16). */
    static const int16_t mixing[SERVO_COUNT][CH_COUNT] = {
        {1000, -1000, 0, 1, -1, INT16_MAX},
        {INT16_MIN, 500, -500, 2, -2, 100},
        {258, -258, 7, -7, 999, -999},
        {1234, -1234, 4321, -4321, 12, -12},
    };

    memset(config, 0, sizeof(*config));
    for (size_t i = 0; i < SERVO_COUNT; i++) {
        config->servos[i].min_us = servo_values[i][0];
        config->servos[i].center_us = servo_values[i][1];
        config->servos[i].max_us = servo_values[i][2];
        config->servos[i].inverted = servo_inverted[i];
    }
    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        config->curves[ch].type = (curve_type_t)curve_values[ch][0];
        config->curves[ch].intensity = curve_values[ch][1];
    }
    for (size_t s = 0; s < SERVO_COUNT; s++) {
        for (size_t ch = 0; ch < CH_COUNT; ch++) {
            config->mixing[s][ch] = mixing[s][ch];
        }
    }
}

/**
 * @brief Compara dois cabeçalhos campo a campo.
 */
static void assert_header_equal(const packet_header_t *expected, const packet_header_t *actual)
{
    TEST_ASSERT_EQUAL_UINT8(expected->version, actual->version);
    TEST_ASSERT_EQUAL_UINT8(expected->type, actual->type);
    TEST_ASSERT_EQUAL_UINT16(expected->sequence, actual->sequence);
    TEST_ASSERT_EQUAL_UINT32(expected->session_id, actual->session_id);
}

/**
 * @brief Compara duas configurações RX campo a campo (sem memcmp, por causa
 *        do padding das structs).
 */
static void assert_config_equal(const rx_settings_t *expected, const rx_settings_t *actual)
{
    for (size_t i = 0; i < SERVO_COUNT; i++) {
        TEST_ASSERT_EQUAL_UINT16(expected->servos[i].min_us, actual->servos[i].min_us);
        TEST_ASSERT_EQUAL_UINT16(expected->servos[i].center_us, actual->servos[i].center_us);
        TEST_ASSERT_EQUAL_UINT16(expected->servos[i].max_us, actual->servos[i].max_us);
        TEST_ASSERT_EQUAL(expected->servos[i].inverted, actual->servos[i].inverted);
    }
    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        TEST_ASSERT_EQUAL_UINT8(expected->curves[ch].type, actual->curves[ch].type);
        TEST_ASSERT_EQUAL_UINT8(expected->curves[ch].intensity, actual->curves[ch].intensity);
    }
    for (size_t s = 0; s < SERVO_COUNT; s++) {
        for (size_t ch = 0; ch < CH_COUNT; ch++) {
            TEST_ASSERT_EQUAL_INT16(expected->mixing[s][ch], actual->mixing[s][ch]);
        }
    }
}

/**
 * @brief Compara dois pacotes campo a campo, consoante o tipo.
 */
static void assert_packet_equal(const protocol_packet_t *expected, const protocol_packet_t *actual)
{
    assert_header_equal(&expected->header, &actual->header);
    switch (expected->header.type) {
    case PACKET_CONTROL:
        for (size_t ch = 0; ch < CH_COUNT; ch++) {
            TEST_ASSERT_EQUAL_INT16(expected->payload.control.channels[ch],
                                    actual->payload.control.channels[ch]);
        }
        break;
    case PACKET_CONFIG_RESPONSE:
    case PACKET_CONFIG_SET:
        assert_config_equal(&expected->payload.config, &actual->payload.config);
        break;
    case PACKET_CONFIG_ACK:
        TEST_ASSERT_EQUAL_UINT8(expected->payload.status, actual->payload.status);
        break;
    default:
        break;
    }
}

/**
 * @brief Faz encode -> decode de um pacote e verifica que os campos se mantêm
 *        e que o tamanho é o esperado.
 *
 * @param packet        Pacote original.
 * @param expected_size Tamanho esperado no ar.
 */
static void assert_round_trip(const protocol_packet_t *packet, size_t expected_size)
{
    uint8_t buffer[PROTOCOL_MAX_SIZE]; /* bytes intermédios */
    size_t written = 0;                /* tamanho devolvido pelo encode */
    protocol_packet_t decoded;         /* resultado do decode */

    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_UINT(expected_size, written);
    memset(&decoded, 0, sizeof(decoded));
    TEST_ASSERT_EQUAL(ESP_OK, protocol_decode(buffer, written, &decoded));
    assert_packet_equal(packet, &decoded);
}

/**
 * @brief Pacote CONTROL válido (todos os canais a 0, Flaps/Gear desligados).
 */
static void make_control_packet(protocol_packet_t *packet)
{
    memset(packet, 0, sizeof(*packet));
    set_header(&packet->header, PACKET_CONTROL, 1, 1);
    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        packet->payload.control.channels[ch] = CONTROL_CENTER;
    }
    packet->payload.control.channels[CH_FLAPS] = (control_value_t)CONTROL_MIN;
    packet->payload.control.channels[CH_GEAR] = (control_value_t)CONTROL_MIN;
}

/* ------------------------------------------------------------------------- */
/* 1. Cabeçalho e CONTROL                                                     */
/* ------------------------------------------------------------------------- */

/** Encode do pacote CONTROL do documento e comparação com todos os bytes. */
static void test_control_encode_matches_vector(void)
{
    protocol_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONTROL, 0x1234, 0x12345678);
    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        packet.payload.control.channels[ch] = CONTROL_VECTOR_CHANNELS[ch];
    }

    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_UINT(PROTOCOL_CONTROL_SIZE, written);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(CONTROL_VECTOR, buffer, PROTOCOL_CONTROL_SIZE);
}

/** Decode do vetor CONTROL e verificação de cada campo. */
static void test_control_decode_vector(void)
{
    protocol_packet_t packet;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_decode(CONTROL_VECTOR, sizeof(CONTROL_VECTOR), &packet));
    TEST_ASSERT_EQUAL_UINT8(1, packet.header.version);
    TEST_ASSERT_EQUAL_UINT8(PACKET_CONTROL, packet.header.type);
    TEST_ASSERT_EQUAL_HEX16(0x1234, packet.header.sequence);
    TEST_ASSERT_EQUAL_HEX32(0x12345678, packet.header.session_id);
    TEST_ASSERT_EQUAL_INT16(32767, packet.payload.control.channels[CH_ROLL]);
    TEST_ASSERT_EQUAL_INT16(-32767, packet.payload.control.channels[CH_PITCH]);
    TEST_ASSERT_EQUAL_INT16(0, packet.payload.control.channels[CH_YAW]);
    TEST_ASSERT_EQUAL_INT16(-100, packet.payload.control.channels[CH_AUX]);
    TEST_ASSERT_EQUAL_INT16(-32767, packet.payload.control.channels[CH_FLAPS]);
    TEST_ASSERT_EQUAL_INT16(32767, packet.payload.control.channels[CH_GEAR]);
}

/* ------------------------------------------------------------------------- */
/* 2. CONFIG_GET                                                              */
/* ------------------------------------------------------------------------- */

/** CONFIG_GET: exatamente 8 bytes (só cabeçalho) e decode correto. */
static void test_config_get_is_header_only(void)
{
    static const uint8_t expected[PROTOCOL_CONFIG_GET_SIZE] = {
        0x01, 0x02, 0x02, 0x01, 0x04, 0x03, 0x02, 0x01, /* seq 0x0102, sessão 0x01020304 */
    };
    protocol_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_GET, 0x0102, 0x01020304);

    uint8_t buffer[PROTOCOL_MAX_SIZE];
    memset(buffer, SENTINEL, sizeof(buffer));
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_UINT(8, written);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, buffer, 8);
    TEST_ASSERT_EQUAL_HEX8(SENTINEL, buffer[8]); /* nada escrito depois do cabeçalho */

    protocol_packet_t decoded;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_decode(expected, sizeof(expected), &decoded));
    assert_header_equal(&packet.header, &decoded.header);
}

/* ------------------------------------------------------------------------- */
/* 3. CONFIG_SET e CONFIG_RESPONSE                                            */
/* ------------------------------------------------------------------------- */

/** CONFIG_SET: encode igual ao vetor independente, decode com todos os campos. */
static void test_config_set_matches_vector(void)
{
    protocol_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_SET, 0xABCD, 0xDEADBEEF);
    make_test_config(&packet.payload.config);

    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_UINT(96, written);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(CONFIG_SET_VECTOR, buffer, 96);

    protocol_packet_t decoded;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_decode(CONFIG_SET_VECTOR, 96, &decoded));
    assert_packet_equal(&packet, &decoded);
}

/** CONFIG_RESPONSE: mesmo payload que o SET, só muda o byte do tipo (3). */
static void test_config_response_matches_vector(void)
{
    uint8_t expected[PROTOCOL_CONFIG_RESPONSE_SIZE];
    memcpy(expected, CONFIG_SET_VECTOR, sizeof(expected)); /* cópia de bytes, não de struct */
    expected[1] = PACKET_CONFIG_RESPONSE;

    protocol_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_RESPONSE, 0xABCD, 0xDEADBEEF);
    make_test_config(&packet.payload.config);

    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_UINT(96, written);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, buffer, 96);

    protocol_packet_t decoded;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_decode(expected, 96, &decoded));
    assert_packet_equal(&packet, &decoded);
}

/* ------------------------------------------------------------------------- */
/* 4. CONFIG_ACK                                                              */
/* ------------------------------------------------------------------------- */

/** CONFIG_ACK: 9 bytes, os três estados (OK, inválido, erro NVS). */
static void test_config_ack_three_states(void)
{
    static const config_status_t states[] = {CONFIG_OK, CONFIG_ERR_INVALID, CONFIG_ERR_STORAGE};

    for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); i++) {
        /* seq 0x0005, sessão 0xCAFEF00D, status = i */
        const uint8_t expected[PROTOCOL_CONFIG_ACK_SIZE] = {
            0x01, 0x05, 0x05, 0x00, 0x0D, 0xF0, 0xFE, 0xCA, (uint8_t)i,
        };
        protocol_packet_t packet;
        memset(&packet, 0, sizeof(packet));
        set_header(&packet.header, PACKET_CONFIG_ACK, 0x0005, 0xCAFEF00D);
        packet.payload.status = states[i];

        uint8_t buffer[PROTOCOL_MAX_SIZE];
        size_t written = 0;
        TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
        TEST_ASSERT_EQUAL_UINT(9, written);
        TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, buffer, 9);

        protocol_packet_t decoded;
        TEST_ASSERT_EQUAL(ESP_OK, protocol_decode(expected, 9, &decoded));
        assert_packet_equal(&packet, &decoded);
    }
}

/* ------------------------------------------------------------------------- */
/* 5. Ida-e-volta (round-trip) para os cinco tipos                            */
/* ------------------------------------------------------------------------- */

/** encode -> decode para CONTROL, GET, RESPONSE, SET e ACK. */
static void test_round_trip_all_types(void)
{
    protocol_packet_t packet;

    /* CONTROL com valores diferentes em cada canal */
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONTROL, 10, 0x11111111);
    packet.payload.control.channels[CH_ROLL] = 1234;
    packet.payload.control.channels[CH_PITCH] = -2345;
    packet.payload.control.channels[CH_YAW] = 3456;
    packet.payload.control.channels[CH_AUX] = -4567;
    packet.payload.control.channels[CH_FLAPS] = (control_value_t)CONTROL_MAX;
    packet.payload.control.channels[CH_GEAR] = (control_value_t)CONTROL_MIN;
    assert_round_trip(&packet, PROTOCOL_CONTROL_SIZE);

    /* CONFIG_GET */
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_GET, 11, 0x22222222);
    assert_round_trip(&packet, PROTOCOL_CONFIG_GET_SIZE);

    /* CONFIG_RESPONSE */
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_RESPONSE, 12, 0x33333333);
    make_test_config(&packet.payload.config);
    assert_round_trip(&packet, PROTOCOL_CONFIG_RESPONSE_SIZE);

    /* CONFIG_SET */
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_SET, 13, 0x44444444);
    make_test_config(&packet.payload.config);
    assert_round_trip(&packet, PROTOCOL_CONFIG_SET_SIZE);

    /* CONFIG_ACK */
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_ACK, 14, 0x55555555);
    packet.payload.status = CONFIG_ERR_STORAGE;
    assert_round_trip(&packet, PROTOCOL_CONFIG_ACK_SIZE);
}

/* ------------------------------------------------------------------------- */
/* 6. Limites                                                                 */
/* ------------------------------------------------------------------------- */

/** Canais em CONTROL_MIN, 0 e CONTROL_MAX passam no encode/decode. */
static void test_limits_control_values(void)
{
    static const int32_t values[] = {CONTROL_MIN, 0, CONTROL_MAX};
    protocol_packet_t packet;

    for (size_t i = 0; i < 3; i++) {
        make_control_packet(&packet);
        for (size_t ch = CH_ROLL; ch <= CH_AUX; ch++) {
            packet.payload.control.channels[ch] = (control_value_t)values[i];
        }
        assert_round_trip(&packet, PROTOCOL_CONTROL_SIZE);
    }
    /* Flaps/Gear nos dois extremos */
    make_control_packet(&packet);
    packet.payload.control.channels[CH_FLAPS] = (control_value_t)CONTROL_MAX;
    packet.payload.control.channels[CH_GEAR] = (control_value_t)CONTROL_MAX;
    assert_round_trip(&packet, PROTOCOL_CONTROL_SIZE);
}

/** sequence 0/65535 e session_id 0/UINT32_MAX, com verificação dos bytes. */
static void test_limits_sequence_and_session(void)
{
    protocol_packet_t packet;
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;

    /* Mínimos: tudo a zero */
    static const uint8_t header_min[8] = {0x01, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_GET, 0, 0);
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(header_min, buffer, 8);
    assert_round_trip(&packet, PROTOCOL_CONFIG_GET_SIZE);

    /* Máximos: tudo a 0xFF */
    static const uint8_t header_max[8] = {0x01, 0x02, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    set_header(&packet.header, PACKET_CONFIG_GET, UINT16_MAX, UINT32_MAX);
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(header_max, buffer, 8);
    assert_round_trip(&packet, PROTOCOL_CONFIG_GET_SIZE);
}

/** Intensidade de curva 0 e 100 (os dois extremos válidos). */
static void test_limits_curve_intensity(void)
{
    protocol_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_SET, 1, 1);
    make_test_config(&packet.payload.config);

    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        packet.payload.config.curves[ch].intensity = 0;
    }
    assert_round_trip(&packet, PROTOCOL_CONFIG_SET_SIZE);

    for (size_t ch = 0; ch < CH_COUNT; ch++) {
        packet.payload.config.curves[ch].intensity = 100;
    }
    assert_round_trip(&packet, PROTOCOL_CONFIG_SET_SIZE);
}

/** Mixing INT16_MIN/INT16_MAX: bytes 00 80 / FF 7F no formato e ida-e-volta. */
static void test_limits_mixing_int16(void)
{
    protocol_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_SET, 1, 1);
    make_test_config(&packet.payload.config);
    packet.payload.config.mixing[0][0] = INT16_MIN; /* offset 48 */
    packet.payload.config.mixing[3][5] = INT16_MAX; /* offset 94 (último) */

    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL_HEX8(0x00, buffer[48]);
    TEST_ASSERT_EQUAL_HEX8(0x80, buffer[49]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, buffer[94]);
    TEST_ASSERT_EQUAL_HEX8(0x7F, buffer[95]);
    assert_round_trip(&packet, PROTOCOL_CONFIG_SET_SIZE);
}

/* ------------------------------------------------------------------------- */
/* 7. Pacotes inválidos (decode)                                              */
/* ------------------------------------------------------------------------- */

/** Versão desconhecida (0, 2, 255) -> ESP_ERR_NOT_SUPPORTED. */
static void test_invalid_version(void)
{
    static const uint8_t versions[] = {0, 2, 255};
    uint8_t bytes[PROTOCOL_CONTROL_SIZE];
    protocol_packet_t packet;

    for (size_t i = 0; i < sizeof(versions); i++) {
        memcpy(bytes, CONTROL_VECTOR, sizeof(bytes));
        bytes[0] = versions[i];
        TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED, protocol_decode(bytes, sizeof(bytes), &packet));
    }
}

/** Tipo desconhecido (0, 6, 255) -> ESP_ERR_NOT_SUPPORTED. */
static void test_invalid_type(void)
{
    static const uint8_t types[] = {0, 6, 255};
    uint8_t bytes[PROTOCOL_CONTROL_SIZE];
    protocol_packet_t packet;

    for (size_t i = 0; i < sizeof(types); i++) {
        memcpy(bytes, CONTROL_VECTOR, sizeof(bytes));
        bytes[1] = types[i];
        TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED, protocol_decode(bytes, sizeof(bytes), &packet));
    }
}

/** Comprimentos curtos e excessivos -> ESP_ERR_INVALID_SIZE, para cada tipo. */
static void test_invalid_lengths(void)
{
    uint8_t bytes[PROTOCOL_MAX_SIZE + 1]; /* +1 para testar "excessivo" no maior tipo */
    protocol_packet_t packet;

    /* Menos do que um cabeçalho (0..7 bytes) */
    memcpy(bytes, CONTROL_VECTOR, PROTOCOL_CONTROL_SIZE);
    for (size_t len = 0; len < PROTOCOL_HEADER_SIZE; len++) {
        TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, protocol_decode(bytes, len, &packet));
    }

    /* Para cada tipo: comprimento certo - 1 e + 1 */
    static const struct { uint8_t type; size_t size; } cases[] = {
        {PACKET_CONTROL, PROTOCOL_CONTROL_SIZE},
        {PACKET_CONFIG_GET, PROTOCOL_CONFIG_GET_SIZE},
        {PACKET_CONFIG_RESPONSE, PROTOCOL_CONFIG_RESPONSE_SIZE},
        {PACKET_CONFIG_SET, PROTOCOL_CONFIG_SET_SIZE},
        {PACKET_CONFIG_ACK, PROTOCOL_CONFIG_ACK_SIZE},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        memset(bytes, 0, sizeof(bytes)); /* o comprimento é verificado antes do payload */
        bytes[0] = PROTOCOL_VERSION;
        bytes[1] = cases[i].type;
        if (cases[i].size > PROTOCOL_HEADER_SIZE) {
            TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, protocol_decode(bytes, cases[i].size - 1, &packet));
        }
        TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, protocol_decode(bytes, cases[i].size + 1, &packet));
    }
}

/** Booleano inverted = 2 -> ESP_ERR_INVALID_ARG. */
static void test_invalid_boolean(void)
{
    uint8_t bytes[PROTOCOL_CONFIG_SET_SIZE];
    protocol_packet_t packet;
    memcpy(bytes, CONFIG_SET_VECTOR, sizeof(bytes));
    bytes[TEST_OFF_SERVO1_INVERTED] = 2;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));
}

/** Tipo de curva 3 / 255 (enum desconhecido) -> ESP_ERR_INVALID_ARG. */
static void test_invalid_curve_enum(void)
{
    uint8_t bytes[PROTOCOL_CONFIG_SET_SIZE];
    protocol_packet_t packet;

    memcpy(bytes, CONFIG_SET_VECTOR, sizeof(bytes));
    bytes[TEST_OFF_CURVE1_TYPE] = 3;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    bytes[TEST_OFF_CURVE1_TYPE] = 255;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    /* O mesmo no encode */
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_SET, 1, 1);
    make_test_config(&packet.payload.config);
    packet.payload.config.curves[CH_YAW].type = (curve_type_t)3;
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), &written));
}

/** Intensidade 101 -> ESP_ERR_INVALID_ARG (decode e encode). */
static void test_invalid_intensity(void)
{
    uint8_t bytes[PROTOCOL_CONFIG_SET_SIZE];
    protocol_packet_t packet;

    memcpy(bytes, CONFIG_SET_VECTOR, sizeof(bytes));
    bytes[TEST_OFF_CURVE1_INTENS] = 101;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    memcpy(bytes, CONFIG_SET_VECTOR, sizeof(bytes));
    bytes[TEST_OFF_CURVE6_INTENS] = 101;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_RESPONSE, 1, 1);
    make_test_config(&packet.payload.config);
    packet.payload.config.curves[CH_GEAR].intensity = 101;
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), &written));
}

/** Estado de ACK desconhecido (3) -> ESP_ERR_INVALID_ARG. */
static void test_invalid_ack_status(void)
{
    const uint8_t bytes[PROTOCOL_CONFIG_ACK_SIZE] = {0x01, 0x05, 0, 0, 0, 0, 0, 0, 3};
    protocol_packet_t packet;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_ACK, 1, 1);
    packet.payload.status = (config_status_t)3;
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), &written));
}

/** CONTROL fora do intervalo (abaixo de CONTROL_MIN / acima de CONTROL_MAX). */
static void test_invalid_control_out_of_range(void)
{
    uint8_t bytes[PROTOCOL_CONTROL_SIZE];
    protocol_packet_t packet;

    /* Roll = INT16_MIN (0x8000), que é sempre < CONTROL_MIN (-CONTROL_MAX) */
    memcpy(bytes, CONTROL_VECTOR, sizeof(bytes));
    bytes[8] = 0x00;
    bytes[9] = 0x80;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    /* Mesmo valor no encode */
    make_control_packet(&packet);
    packet.payload.control.channels[CH_PITCH] = INT16_MIN;
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), &written));

#if CONTROL_BITS < 16
    /* Com resolução menor que 16 bits também existe "acima de CONTROL_MAX". */
    make_control_packet(&packet);
    packet.payload.control.channels[CH_YAW] = (control_value_t)(CONTROL_MAX + 1);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), &written));
#endif
}

/** Flaps/Gear com valores intermédios (0, -100, CONTROL_MAX-1) -> inválido. */
static void test_invalid_flaps_gear_intermediate(void)
{
    uint8_t bytes[PROTOCOL_CONTROL_SIZE];
    protocol_packet_t packet;

    /* Decode: Flaps = 0 (bytes 16..17) */
    memcpy(bytes, CONTROL_VECTOR, sizeof(bytes));
    bytes[16] = 0x00;
    bytes[17] = 0x00;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    /* Decode: Gear = -100 (bytes 18..19) */
    memcpy(bytes, CONTROL_VECTOR, sizeof(bytes));
    bytes[18] = 0x9C;
    bytes[19] = 0xFF;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));

    /* Encode: Flaps = CONTROL_MAX - 1 e Gear = 0 */
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    make_control_packet(&packet);
    packet.payload.control.channels[CH_FLAPS] = (control_value_t)(CONTROL_MAX - 1);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), &written));
    make_control_packet(&packet);
    packet.payload.control.channels[CH_GEAR] = 0;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), &written));
}

/** Encode com versão ou tipo desconhecido -> ESP_ERR_NOT_SUPPORTED. */
static void test_encode_unknown_version_or_type(void)
{
    protocol_packet_t packet;
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;

    make_control_packet(&packet);
    packet.header.version = 2;
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED, protocol_encode(&packet, buffer, sizeof(buffer), &written));

    make_control_packet(&packet);
    packet.header.type = (packet_type_t)0;
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED, protocol_encode(&packet, buffer, sizeof(buffer), &written));

    make_control_packet(&packet);
    packet.header.type = (packet_type_t)6;
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED, protocol_encode(&packet, buffer, sizeof(buffer), &written));
}

/* ------------------------------------------------------------------------- */
/* 8. Argumentos e buffers                                                    */
/* ------------------------------------------------------------------------- */

/** Ponteiros NULL -> ESP_ERR_INVALID_ARG. */
static void test_null_arguments(void)
{
    protocol_packet_t packet;
    uint8_t buffer[PROTOCOL_MAX_SIZE];
    size_t written = 0;
    make_control_packet(&packet);

    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(NULL, buffer, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, NULL, sizeof(buffer), &written));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_encode(&packet, buffer, sizeof(buffer), NULL));

    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(NULL, PROTOCOL_CONTROL_SIZE, &packet));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(CONTROL_VECTOR, PROTOCOL_CONTROL_SIZE, NULL));
}

/**
 * Capacidade insuficiente -> ESP_ERR_INVALID_SIZE e buffer intacto;
 * capacidade exata -> ESP_OK e a sentinela logo a seguir não é alterada.
 */
static void test_capacity_and_sentinel(void)
{
    protocol_packet_t packet;
    memset(&packet, 0, sizeof(packet));
    set_header(&packet.header, PACKET_CONFIG_SET, 0xABCD, 0xDEADBEEF);
    make_test_config(&packet.payload.config);

    /* Buffer maior do que o pacote, todo preenchido com a sentinela. */
    uint8_t buffer[PROTOCOL_MAX_SIZE + 4];
    size_t written = 123;

    /* Capacidade 95 (falta 1 byte): erro, nada escrito, *written = 0 */
    memset(buffer, SENTINEL, sizeof(buffer));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE,
                      protocol_encode(&packet, buffer, PROTOCOL_CONFIG_SET_SIZE - 1, &written));
    TEST_ASSERT_EQUAL_UINT(0, written);
    for (size_t i = 0; i < sizeof(buffer); i++) {
        TEST_ASSERT_EQUAL_HEX8(SENTINEL, buffer[i]);
    }

    /* Capacidade exata 96: OK e bytes 96.. intactos */
    TEST_ASSERT_EQUAL(ESP_OK, protocol_encode(&packet, buffer, PROTOCOL_CONFIG_SET_SIZE, &written));
    TEST_ASSERT_EQUAL_UINT(PROTOCOL_CONFIG_SET_SIZE, written);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(CONFIG_SET_VECTOR, buffer, PROTOCOL_CONFIG_SET_SIZE);
    for (size_t i = PROTOCOL_CONFIG_SET_SIZE; i < sizeof(buffer); i++) {
        TEST_ASSERT_EQUAL_HEX8(SENTINEL, buffer[i]);
    }

    /* CONTROL com capacidade 0 e 19 também falha sem escrever */
    make_control_packet(&packet);
    memset(buffer, SENTINEL, sizeof(buffer));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, protocol_encode(&packet, buffer, 0, &written));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE,
                      protocol_encode(&packet, buffer, PROTOCOL_CONTROL_SIZE - 1, &written));
    TEST_ASSERT_EQUAL_HEX8(SENTINEL, buffer[0]);
}

/** Decode com erro não altera o pacote de saída. */
static void test_decode_error_keeps_output(void)
{
    protocol_packet_t packet;
    make_control_packet(&packet);
    packet.header.sequence = 0x7777; /* marca para verificar que não muda */

    uint8_t bytes[PROTOCOL_CONTROL_SIZE];
    memcpy(bytes, CONTROL_VECTOR, sizeof(bytes));
    bytes[16] = 0x00; /* Flaps intermédio -> inválido, mas cabeçalho já lido */
    bytes[17] = 0x00;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, protocol_decode(bytes, sizeof(bytes), &packet));
    TEST_ASSERT_EQUAL_HEX16(0x7777, packet.header.sequence);
}

/* ------------------------------------------------------------------------- */
/* Ponto de entrada                                                           */
/* ------------------------------------------------------------------------- */

/**
 * @brief Corre todos os testes e imprime o resumo do Unity
 *        ("N Tests 0 Failures 0 Ignored" e "OK" se tudo passar).
 */
void app_main(void)
{
    UNITY_BEGIN();

    /* 1. Cabeçalho e CONTROL */
    RUN_TEST(test_control_encode_matches_vector);
    RUN_TEST(test_control_decode_vector);
    /* 2. CONFIG_GET */
    RUN_TEST(test_config_get_is_header_only);
    /* 3. CONFIG_SET e RESPONSE */
    RUN_TEST(test_config_set_matches_vector);
    RUN_TEST(test_config_response_matches_vector);
    /* 4. CONFIG_ACK */
    RUN_TEST(test_config_ack_three_states);
    /* 5. Round-trip */
    RUN_TEST(test_round_trip_all_types);
    /* 6. Limites */
    RUN_TEST(test_limits_control_values);
    RUN_TEST(test_limits_sequence_and_session);
    RUN_TEST(test_limits_curve_intensity);
    RUN_TEST(test_limits_mixing_int16);
    /* 7. Pacotes inválidos */
    RUN_TEST(test_invalid_version);
    RUN_TEST(test_invalid_type);
    RUN_TEST(test_invalid_lengths);
    RUN_TEST(test_invalid_boolean);
    RUN_TEST(test_invalid_curve_enum);
    RUN_TEST(test_invalid_intensity);
    RUN_TEST(test_invalid_ack_status);
    RUN_TEST(test_invalid_control_out_of_range);
    RUN_TEST(test_invalid_flaps_gear_intermediate);
    RUN_TEST(test_encode_unknown_version_or_type);
    /* 8. Argumentos e buffers */
    RUN_TEST(test_null_arguments);
    RUN_TEST(test_capacity_and_sentinel);
    RUN_TEST(test_decode_error_keeps_output);

    UNITY_END();
}
