/*
 * servo.h - interface do driver dos 4 servos SG90 (ESP32-C6, ESP-IDF).
 *
 * O que é um servo SG90 e como se controla:
 *   O servo recebe um sinal PWM de 50 Hz (um impulso a cada 20 ms).
 *   A LARGURA desse impulso (o tempo que o sinal fica a 1) diz o ângulo:
 *     ~500 us  -> um extremo (cerca de 0 graus)
 *     1500 us  -> centro (cerca de 90 graus)
 *     ~2500 us -> o outro extremo (cerca de 180 graus)
 *
 * Ligações usadas pelo driver (ver servo.c):
 *   servo 1 (canal 0) -> GPIO20
 *   servo 2 (canal 1) -> GPIO21
 *   servo 3 (canal 2) -> GPIO22
 *   servo 4 (canal 3) -> GPIO23
 *   Os servos devem ser alimentados por uma fonte de 5 V própria, com o GND
 *   comum ao GND do ESP32-C6 (o pino de 3,3 V da placa não aguenta a corrente).
 *
 * Como se usa:
 *   1. Chamar servo_init() uma vez no arranque (os 4 servos vão para o centro).
 *   2. Chamar servo_set_us(canal, largura) sempre que se quiser mudar a posição
 *      de um servo.
 */

#pragma once        // garante que este ficheiro só é incluído uma vez por ficheiro .c
#include "esp_err.h"    // tipo esp_err_t e códigos de erro (ESP_OK, ESP_ERR_INVALID_ARG, ...)

/*
 * servo_init
 * O que faz: prepara o periférico LEDC (o gerador de PWM do ESP32-C6) para
 *            gerar 50 Hz e liga os 4 canais PWM aos pinos GPIO20..23, já com
 *            impulso de 1500 us (todos os servos ao centro).
 * Parâmetros: nenhum.
 * Retorno: ESP_OK se correu tudo bem; outro código de erro se o timer ou algum
 *          dos canais não puder ser configurado (é também impressa uma mensagem
 *          com a tag "SERVO" a explicar o que falhou).
 */
esp_err_t servo_init(void);

/*
 * servo_set_us
 * O que faz: muda a largura do impulso de UM servo, ou seja, a sua posição.
 * Parâmetros:
 *   channel  - número do servo a mexer: 0 a 3 (0 = GPIO20, 1 = GPIO21,
 *              2 = GPIO22, 3 = GPIO23).
 *   pulse_us - largura do impulso em microssegundos: 500 a 2500
 *              (1500 = centro).
 * Retorno: ESP_OK se a posição foi aplicada;
 *          ESP_ERR_INVALID_ARG se o canal ou a largura estiverem fora dos limites
 *          (nesse caso o servo não é mexido);
 *          outro código de erro se o LEDC falhar.
 * Nota: servo_init() tem de ter sido chamado antes.
 */
esp_err_t servo_set_us(unsigned channel, unsigned pulse_us);
