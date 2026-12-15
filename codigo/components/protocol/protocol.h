#pragma once
#include <stddef.h>
#include "esp_err.h"
#include "control_types.h"

#define PROTOCOL_VERSION 1
#define PROTOCOL_HEADER_SIZE 8
#define PROTOCOL_CONTROL_SIZE 20
#define PROTOCOL_CONFIG_GET_SIZE 8
#define PROTOCOL_CONFIG_RESPONSE_SIZE 96
#define PROTOCOL_CONFIG_SET_SIZE 96
#define PROTOCOL_CONFIG_ACK_SIZE 9
#define PROTOCOL_MAX_SIZE PROTOCOL_CONFIG_SET_SIZE
#define CONTROL_PERIOD_MS 20
#define CONFIG_TIMEOUT_MS 250
#define CONFIG_MAX_ATTEMPTS 3
#define FAILSAFE_TIMEOUT_MS 200

typedef enum : uint8_t {
    PACKET_CONTROL = 1,
    PACKET_CONFIG_GET,
    PACKET_CONFIG_RESPONSE,
    PACKET_CONFIG_SET,
    PACKET_CONFIG_ACK
} packet_type_t;

typedef enum : uint8_t {
    CONFIG_OK, CONFIG_ERR_INVALID, CONFIG_ERR_STORAGE
} config_status_t;

typedef struct {
    uint8_t version;
    packet_type_t type;
    uint16_t sequence;
    uint32_t session_id;
} packet_header_t;

typedef struct {
    packet_header_t header;
    union {
        control_data_t control;
        rx_settings_t config; // SET and RESPONSE
        config_status_t status; // ACK
    } payload;
} protocol_packet_t;

// Explicit little-endian wire encoding; never memcpy the C structs to the wire.
// Encode writes *written on success. Decode checks version, type, exact length,
// enum/boolean ranges and CONTROL bounds. Application checks config semantics.
esp_err_t protocol_encode(const protocol_packet_t *packet, uint8_t *buffer,
                          size_t capacity, size_t *written);
esp_err_t protocol_decode(const uint8_t *buffer, size_t length,
                          protocol_packet_t *packet);
