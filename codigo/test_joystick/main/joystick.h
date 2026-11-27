#pragma once
#include "esp_err.h"

#define JOYSTICK_AXES 4
#define JOYSTICK_MAX 4095

typedef struct {
    int min;
    int center;
    int max;
} joystick_calibration_t;

esp_err_t joystick_init(void);
esp_err_t joystick_read(int values[JOYSTICK_AXES]);
esp_err_t joystick_read_filtered(int raw[JOYSTICK_AXES],
                                 int filtered[JOYSTICK_AXES]);
void joystick_calibration_reset(joystick_calibration_t *cal);
void joystick_calibration_adjust(joystick_calibration_t *cal, char key);
int joystick_calibration_apply(int raw, const joystick_calibration_t *cal);
