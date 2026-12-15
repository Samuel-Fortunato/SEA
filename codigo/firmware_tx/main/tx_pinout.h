#pragma once
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"

#define TX_J1_X ADC_CHANNEL_0
#define TX_J1_Y ADC_CHANNEL_1
#define TX_J2_X ADC_CHANNEL_2
#define TX_J2_Y ADC_CHANNEL_3
#define TX_I2C_SDA GPIO_NUM_6
#define TX_I2C_SCL GPIO_NUM_7
#define TX_I2C_HZ 100000
// Ordem física (esquerda -> direita): Flaps, Down, OK, Up, Gear.
#define TX_BTN_FLAPS GPIO_NUM_19
#define TX_BTN_GEAR GPIO_NUM_20
#define TX_BTN_UP GPIO_NUM_22
#define TX_BTN_DOWN GPIO_NUM_21
#define TX_BTN_OK GPIO_NUM_23
