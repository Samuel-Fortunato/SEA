#pragma once
#include "joystick.h"

void draw_joysticks(const int a[JOYSTICK_AXES],
                    const int filtered[JOYSTICK_AXES],
                    const joystick_calibration_t cal[JOYSTICK_AXES],
                    unsigned selected);
