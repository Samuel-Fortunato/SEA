#pragma once
#include "joystick.h"

void draw_joysticks(const int *a, const int *filtered,
                    const joystick_calibration_t *cal,
                    unsigned axis_count, unsigned selected);
