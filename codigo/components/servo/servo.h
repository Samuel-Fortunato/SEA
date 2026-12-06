/** @file servo.h
 * @brief Driver PWM para servos SG90 usando o LEDC a 50 Hz.
 *
 * @note Alimentar os servos com uma fonte de 5 V externa e GND comum ao ESP32.
 * Os limites dos pulsos dependem de cada servo e da montagem mecânica.
 */
#pragma once
#include "esp_err.h"
#include "driver/gpio.h"

/** @brief Configuração individual de um canal PWM */
typedef struct {
    gpio_num_t gpio;     /**< GPIO do sinal PWM */
    unsigned min_us;     /**< Largura mínima do pulso em us */
    unsigned max_us;     /**< Largura máxima do pulso em us */
    unsigned initial_us; /**< Pulso inicial em us, dentro dos limites */
} servo_channel_config_t;

/**
 * @brief Configura o timer LEDC a 50 Hz e inicializa os canais PWM
 *
 * @param channels Array com a configuração dos servos
 * @param channel_count Numero de canais a inicializar
 * @return ESP_OK se tudo bem, ESP_ERR_INVALID_STATE se já inicializado,
 * ESP_ERR_INVALID_ARG se a config for inválida, senão erro do LEDC.
 * @note A config é copiada no init. O índice na array corresponde ao canal
 * utilizado em servo_set_us().
 */
esp_err_t servo_init(const servo_channel_config_t *channels, unsigned channel_count);

/**
 * @brief Altera a largura do pulso PWM de um servo
 *
 * @param channel Índice do canal (a partir de 0)
 * @param pulse_us Largura do pulso em us, entre min_us e max_us do canal
 * @return ESP_OK se tudo bem, ESP_ERR_INVALID_STATE se não inicializado,
 * ESP_ERR_INVALID_ARG se o canal ou pulso for inválido, senão erro do LEDC.
 * @note O PWM é atualizado, não existe feedback da posição real do servo.
 */
esp_err_t servo_set_us(unsigned channel, unsigned pulse_us);
