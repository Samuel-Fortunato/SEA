#pragma once
#include "esp_err.h"

/** @brief Configuração de um canal PWM para um servo */
typedef struct {
    int gpio;
    unsigned min_us;
    unsigned max_us;
    unsigned initial_us;
} servo_channel_config_t;

/**
 * @brief Configura os canais PWM para os servos, a 50 Hz
 *
 * @param channels Array com a configuração de cada canal
 * @param channel_count Numero de canais a inicializar
 * @return ESP_OK se tudo bem, senão erro.
 * @note O índice na array corresponde ao canal usado em servo_set_us().
 * A configuração é copiada no init.
 */
esp_err_t servo_init(const servo_channel_config_t *channels, unsigned channel_count);

/**
 * @brief Altera a largura do pulso de um canal, dentro dos limites configurados
 *
 * @param channel Índice do canal (a partir de 0)
 * @param pulse_us Largura do pulso em microssegundos
 * @return ESP_OK se tudo bem, senão erro.
 */
esp_err_t servo_set_us(unsigned channel, unsigned pulse_us);
