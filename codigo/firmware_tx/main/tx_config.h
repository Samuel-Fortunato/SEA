#pragma once
#include "control_types.h"
#include "esp_err.h"

typedef struct {
    uint16_t min, center, max;
    uint16_t dead_zone; // ADC counts around calibrated center
    bool inverted;
} tx_axis_config_t;

typedef struct {
    uint16_t max_angle_cdeg;
    int16_t offset_cdeg;
} tx_imu_axis_config_t;

typedef struct {
    control_mode_t mode;
    tx_axis_config_t axes[JOYSTICK_AXIS_COUNT];
    tx_imu_axis_config_t imu[IMU_AXIS_COUNT]; // roll, pitch
} tx_config_t;

// TODO: versioned NVS, defaults, validation; caller initializes NVS.
void tx_config_defaults(tx_config_t *config);
bool tx_config_valid(const tx_config_t *config);
esp_err_t tx_config_load(tx_config_t *config);
esp_err_t tx_config_save(const tx_config_t *config);
