#pragma once
#include "mpu6050.h"

/**
 * @brief Apresenta os 6 eixos do MPU6050, temperatura e inclinação estimada no terminal
 *
 * @param sample Struct com as leituras atuais do sensor
 */
void draw_mpu6050(const mpu6050_sample_t *sample);
