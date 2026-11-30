/*
 * servo.h - interface do driver dos servos SG90 (ESP32-C6, ESP-IDF).
 *
 * O que é um servo SG90 e como se controla:
 *   O servo recebe um sinal PWM de 50 Hz (um impulso a cada 20 ms).
 *   A LARGURA desse impulso (o tempo que o sinal fica a 1) diz o ângulo:
 *     ~500 us  -> um extremo (cerca de 0 graus)
 *     1500 us  -> centro (cerca de 90 graus)
 *     ~2500 us -> o outro extremo (cerca de 180 graus)
 *
 * Os pinos e os limites de cada servo já não estão fixos no driver: quem chama
 * servo_init() passa um array com a configuração de cada um (por exemplo, 4
 * servos nos GPIO20..23).
 *   Os servos devem ser alimentados por uma fonte de 5 V própria, com o GND
 *   comum ao GND do ESP32-C6 (o pino de 3,3 V da placa não aguenta a corrente).
 *
 * Como se usa:
 *   1. Preencher um array de servo_channel_config_t, um elemento por servo.
 *   2. Chamar servo_init(array, n) uma vez no arranque (cada servo vai para o
 *      seu impulso inicial).
 *   3. Chamar servo_set_us(canal, largura) sempre que se quiser mudar a posição
 *      de um servo.
 */

#pragma once        // garante que este ficheiro só é incluído uma vez por ficheiro .c
#include "esp_err.h"    // tipo esp_err_t e códigos de erro (ESP_OK, ESP_ERR_INVALID_ARG, ...)

/*
 * servo_channel_config_t
 * Configuração de UM servo (um canal PWM):
 *   gpio       - pino onde está ligado o sinal do servo.
 *   min_us     - largura mínima permitida do impulso, em us (ex.: 500).
 *   max_us     - largura máxima permitida do impulso, em us (ex.: 2500).
 *                Os limites protegem o servo de bater no batente mecânico.
 *   initial_us - largura do impulso aplicada logo no servo_init (ex.: 1500 = centro).
 *                Tem de estar entre min_us e max_us.
 */
typedef struct {
    int gpio;
    unsigned min_us;
    unsigned max_us;
    unsigned initial_us;
} servo_channel_config_t;

/*
 * servo_init
 * O que faz: prepara o periférico LEDC (o gerador de PWM do ESP32-C6) para
 *            gerar 50 Hz e liga um canal PWM a cada pino indicado, já com o
 *            impulso inicial de cada servo.
 * Parâmetros:
 *   channels      - array com a configuração de cada servo. O índice no array
 *                   é o número do canal usado depois em servo_set_us().
 *                   A configuração é copiada, por isso o array pode deixar de
 *                   existir depois da chamada.
 *   channel_count - quantos servos tem o array.
 * Retorno: ESP_OK se correu tudo bem;
 *          ESP_ERR_INVALID_STATE se já tinha sido inicializado;
 *          ESP_ERR_INVALID_ARG se a configuração for inválida (pino inválido ou
 *          repetido, limites incoerentes);
 *          outro código de erro se o LEDC falhar (é também impressa uma mensagem
 *          com a tag "SERVO" a explicar o que falhou).
 */
esp_err_t servo_init(const servo_channel_config_t *channels, unsigned channel_count);

/*
 * servo_set_us
 * O que faz: muda a largura do impulso de UM servo, ou seja, a sua posição.
 * Parâmetros:
 *   channel  - número do servo a mexer: 0 a channel_count-1 (a posição dele no
 *              array dado a servo_init).
 *   pulse_us - largura do impulso em microssegundos, entre o min_us e o max_us
 *              configurados para esse canal.
 * Retorno: ESP_OK se a posição foi aplicada;
 *          ESP_ERR_INVALID_STATE se servo_init() ainda não foi chamado;
 *          ESP_ERR_INVALID_ARG se o canal ou a largura estiverem fora dos limites
 *          (nesse caso o servo não é mexido);
 *          outro código de erro se o LEDC falhar.
 */
esp_err_t servo_set_us(unsigned channel, unsigned pulse_us);