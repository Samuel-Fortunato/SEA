#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "protocol.h"
#include "tx_config.h"

#define TX_ADC_QUEUE_LEN 1
#define TX_IMU_QUEUE_LEN 1
#define TX_BUTTON_QUEUE_LEN 16
#define TX_REQUEST_QUEUE_LEN 1
#define TX_REPLY_QUEUE_LEN 2
#define TX_RESULT_QUEUE_LEN 1
#define JOYSTICK_PERIOD_MS 10
#define IMU_PERIOD_MS 10
#define UI_REFRESH_MS 100
#define DIAGNOSTICS_PERIOD_MS 1000
#define TX_INPUT_MAX_AGE_MS 100 // initial value, tune in integration

#define TX_TRANSMISSION_PRIORITY 6
#define TX_JOYSTICK_PRIORITY 5
#define TX_IMU_PRIORITY 5
#define TX_BUTTON_PRIORITY 4
#define TX_INTERFACE_PRIORITY 3
#define TX_DIAGNOSTICS_PRIORITY 1
#define TX_TRANSMISSION_STACK_BYTES 4096
#define TX_JOYSTICK_STACK_BYTES 3072
#define TX_IMU_STACK_BYTES 4096
#define TX_BUTTON_STACK_BYTES 2048
#define TX_INTERFACE_STACK_BYTES 4096
#define TX_DIAGNOSTICS_STACK_BYTES 4096

typedef struct {
    uint16_t raw[JOYSTICK_AXIS_COUNT];
    uint16_t filtered[JOYSTICK_AXIS_COUNT];
    control_value_t normalized[JOYSTICK_AXIS_COUNT];
    int64_t timestamp_us;
} joystick_sample_t;

typedef struct {
    int16_t roll_cdeg, pitch_cdeg; // Ângulos medidos, antes da correção dos offsets.
    control_value_t roll, pitch;
    int64_t timestamp_us;
} imu_sample_t;

typedef enum : uint8_t {
    BTN_FLAPS, BTN_GEAR, BTN_UP, BTN_DOWN, BTN_OK, BTN_COUNT
} button_id_t;

typedef enum : uint8_t { REMOTE_CONFIG_GET, REMOTE_CONFIG_SET } remote_request_type_t;
typedef enum : uint8_t {
    REMOTE_OK, REMOTE_ERR_INVALID, REMOTE_ERR_STORAGE,
    REMOTE_ERR_TIMEOUT, REMOTE_ERR_PROTOCOL // SET timeout: estado remoto desconhecido
} remote_status_t;

typedef struct {
    remote_request_type_t type;
    rx_config_t config; // SET only
} remote_request_t;
// A interface envia um pedido e consome o resultado antes de iniciar outro.
// Após timeout SET, consultar via GET antes de voltar a editar a configuração.

typedef struct {
    remote_request_type_t type;
    remote_status_t status;
    rx_config_t config; // successful GET only
} remote_result_t;

// Wi-Fi callback copies bytes before returning; task validates and decodes.
typedef struct {
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    uint16_t length;
    uint8_t mac[6];
    int8_t rssi;
} tx_reply_t;

typedef struct {
    tx_config_t config;
    bool flaps, gear; // volatile operational state, not NVS
} tx_state_t;

typedef struct {
    uint32_t adc_errors, imu_errors, button_drops;
    uint32_t control_sent, send_errors, reply_drops, config_timeouts;
    int8_t last_rssi;
    int64_t last_control_us;
} tx_diagnostics_t;

typedef struct {
    uint8_t peer_mac[6]; // RX station MAC, set before registering callbacks
    QueueHandle_t adc_queue, imu_queue, button_queue;
    QueueHandle_t remote_request_queue, espnow_reply_queue, remote_result_queue;
    SemaphoreHandle_t state_mutex;
    tx_state_t state;
    portMUX_TYPE diagnostics_lock; // initialize portMUX_INITIALIZER_UNLOCKED
    tx_diagnostics_t diagnostics;
    TaskHandle_t transmission_task; // send completion notification, one in flight
} tx_context_t;

// Each receives tx_context_t*; main initializes resources before starting tasks.
/**
 * @brief Lê e normaliza os quatro eixos dos joysticks a cada 10 ms.
 * @param arg Contexto TX (tx_context_t*).
 * @note O main inicializa o driver, a calibração, o mutex e a queue ADC.
 * Publica apenas amostras válidas; a calibração ativa deve ser validada.
 */
void task_joystick(void *arg);
/**
 * @brief Estima a inclinação e normaliza Roll e Pitch a cada 10 ms.
 * @param arg Contexto TX (tx_context_t*).
 * @note O main inicializa o MPU6050, a calibração, o mutex e a queue IMU.
 * A estimação pelo acelerómetro pressupõe pouca aceleração linear.
 */
void task_imu(void *arg);
void task_buttons(void *arg);
void task_interface(void *arg);
/**
 * @brief Envia CONTROL a 50 Hz e gere pedidos CONFIG com apenas um envio ESP-NOW em curso.
 * @param arg Contexto TX (tx_context_t*).
 * @note O main regista o peer e os callbacks antes de criar a task.
 * Suspende CONTROL se as amostras necessárias estiverem ausentes ou antigas.
 */
void task_transmission(void *arg);
/**
 * @brief Apresenta amostras e contadores de diagnóstico no monitor série a 1 Hz.
 * @param arg Contexto TX (tx_context_t*).
 * @note Não consome as queues e imprime fora das secções críticas.
 */
void task_diagnostics(void *arg);
