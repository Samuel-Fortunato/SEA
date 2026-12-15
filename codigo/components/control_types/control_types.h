#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef int16_t control_value_t;
#define CONTROL_BITS 16
#define CONTROL_MAX ((INT32_C(1) << (CONTROL_BITS - 1)) - 1)
#define CONTROL_MIN (-CONTROL_MAX)
#define CONTROL_CENTER 0
#define SERVO_COUNT 4
#define JOYSTICK_AXIS_COUNT 4
#define IMU_AXIS_COUNT 2
#define MIX_SCALE 1000
static_assert(CONTROL_BITS >= 2 && CONTROL_BITS <= 16);

typedef enum : uint8_t {
    CH_ROLL, CH_PITCH, CH_YAW, CH_AUX, CH_FLAPS, CH_GEAR, CH_COUNT
} control_channel_t;

typedef enum : uint8_t {
    MODE_JOYSTICK, MODE_IMU
} control_mode_t;

typedef enum : uint8_t {
    CURVE_LINEAR, CURVE_EXPONENTIAL, CURVE_SIGMOID
} curve_type_t;

typedef struct {
    control_value_t channels[CH_COUNT];
} control_data_t;

typedef struct {
    uint16_t min_us, center_us, max_us;
    bool inverted;
} servo_config_t;

typedef struct {
    curve_type_t type;
    uint8_t intensity; // 0..100 percent
} curve_config_t;

typedef struct {
    servo_config_t servos[SERVO_COUNT];
    curve_config_t curves[CH_COUNT];
    int16_t mixing[SERVO_COUNT][CH_COUNT]; // 1000 = unity
} rx_settings_t;

static_assert(sizeof(control_mode_t) == 1);
static_assert(sizeof(curve_type_t) == 1);
static_assert(sizeof(control_channel_t) == 1);
