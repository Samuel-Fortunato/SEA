#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "protocol.h"
#include "tx_config.h"
#include "tx_settings.h"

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
    rx_settings_t config; // SET only
} remote_request_t;
// A interface envia um pedido e consome o resultado antes de iniciar outro.
// Após timeout SET, consultar via GET antes de voltar a editar a configuração.

typedef struct {
    remote_request_type_t type;
    remote_status_t status;
    rx_settings_t config; // successful GET only
} remote_result_t;

// Wi-Fi callback copies bytes before returning; task validates and decodes.
typedef struct {
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    uint16_t length;
    uint8_t mac[6];
    int8_t rssi;
} tx_reply_t;

typedef struct {
    tx_settings_t config;
    bool flaps, gear; // volatile operational state, not NVS
} tx_state_t;

typedef struct {
    uint32_t adc_errors, imu_errors, button_drops;
    uint32_t control_sent, send_errors, callback_timeouts, reply_drops, config_timeouts;
    bool lcd_online, adc_initialized, imu_initialized, buttons_online;
    bool radio_online, settings_loaded;
    uint32_t lcd_disconnects, lcd_recoveries;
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
 * Aplica uma média móvel ao acelerómetro antes de calcular os ângulos.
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

// Capturar os logs antes de inicializar os periféricos.
void tx_diagnostics_init(void);
// Tentar a primeira inicialização do LCD quando falhou no arranque.
esp_err_t tx_lcd_retry_init(void);
