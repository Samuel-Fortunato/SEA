#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "protocol.h"

#define RX_QUEUE_LEN 16
#define DIAGNOSTICS_PERIOD_MS 1000
#define RX_ACTUATION_PRIORITY 5
#define RX_DIAGNOSTICS_PRIORITY 1
#define RX_ACTUATION_STACK_BYTES 4096
#define RX_DIAGNOSTICS_STACK_BYTES 4096

typedef enum : uint8_t {
    RX_WAITING, RX_CONNECTED, RX_FAILSAFE
} rx_link_state_t;

typedef struct {
    uint8_t bytes[PROTOCOL_MAX_SIZE];
    uint16_t length;
    uint8_t mac[6];
    int8_t rssi;
    int64_t received_us; // arrival timestamp, not dequeue time
} rx_packet_t;

typedef struct {
    rx_link_state_t link;
    uint16_t pwm_us[SERVO_COUNT];
    uint32_t received, invalid, queue_drops, control_lost, config_errors;
    int8_t last_rssi;
    int64_t last_control_us;
} rx_diagnostics_t;

typedef struct {
    uint8_t peer_mac[6]; // TX station MAC, set before registering callbacks
    QueueHandle_t rx_queue;
    rx_config_t config; // main loads; actuation task sole owner thereafter
    portMUX_TYPE diagnostics_lock;
    rx_diagnostics_t diagnostics;
    TaskHandle_t actuation_task; // send completion notification if used
} rx_context_t;

void task_actuation(void *arg);
void task_diagnostics(void *arg);
