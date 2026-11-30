/*
 * servo.c - driver dos servos SG90 (ESP32-C6, ESP-IDF).
 *
 * Usa o periférico LEDC do ESP32-C6, que gera sinais PWM em hardware: depois de
 * configurado, o sinal continua a ser gerado sozinho, sem o CPU ter de fazer nada.
 *
 * Organização do LEDC usada aqui:
 *   - 1 timer (LEDC_TIMER_0) define a frequência (50 Hz) e a resolução (14 bits).
 *   - N canais (0..channel_count-1), todos ligados a esse timer; cada canal tem o
 *     seu pino, os seus limites de impulso e o seu duty independentes, definidos
 *     por quem chama servo_init().
 *
 * Conta principal: o período é 20 ms = 20000 us e a resolução é 14 bits, ou seja,
 * o período está dividido em 2^14 = 16384 passos. Cada passo vale
 * 20000 / 16384 = ~1,22 us. Um impulso de 1500 us corresponde então a
 * 1500 * 16384 / 20000 = ~1229 passos (é este número, o "duty", que o LEDC recebe).
 */

#include <stdint.h>         // tipo uint32_t (inteiro sem sinal de 32 bits), usado para o duty
#include "servo.h"          // declarações públicas deste driver (servo_channel_config_t,
                            // servo_init, servo_set_us)
#include "driver/ledc.h"    // driver LEDC do ESP-IDF: ledc_timer_config, ledc_channel_config,
                            // ledc_set_duty, ledc_update_duty, ledc_stop e as constantes LEDC_*
#include "driver/gpio.h"    // GPIO_IS_VALID_OUTPUT_GPIO: confirma que um pino pode ser saída
#include "esp_check.h"      // macros ESP_RETURN_ON_ERROR e ESP_RETURN_ON_FALSE: se algo falhar,
                            // imprimem uma mensagem de erro e saem da função com esse erro
#include "esp_log.h"        // ESP_LOGE: imprime mensagens de erro no monitor série
#include "soc/soc_caps.h"   // SOC_LEDC_CHANNEL_NUM: nº de canais LEDC que o chip tem

/*
 * MODE
 * Modo de velocidade do LEDC. O ESP32-C6 só tem o modo "low speed", por isso é
 * sempre este o usado no timer e em todos os canais.
 */
#define MODE LEDC_LOW_SPEED_MODE

/*
 * BITS
 * Resolução do PWM: 14 bits, ou seja, cada período de 20 ms é dividido em
 * 2^14 = 16384 passos (~1,22 us por passo). Mais bits = posição mais fina.
 */
#define BITS LEDC_TIMER_14_BIT

/*
 * PERIOD_US
 * Período do PWM em microssegundos: 20000 us = 20 ms, que corresponde a 50 Hz
 * (a frequência que os servos SG90 esperam). O "U" diz que é um número sem sinal.
 */
#define PERIOD_US 20000U

/*
 * config
 * Cópia da configuração de cada canal (pino, limites min/max e impulso inicial),
 * guardada por servo_init() para servo_set_us() poder validar os limites de cada
 * servo. O tamanho máximo é o nº de canais LEDC do hardware.
 */
static servo_channel_config_t config[SOC_LEDC_CHANNEL_NUM];

/*
 * num_channels
 * Nº de canais configurados. Vale 0 enquanto servo_init() não tiver corrido com
 * sucesso, e serve também para saber se o driver já foi inicializado.
 */
static unsigned num_channels;

/*
 * pulse_to_duty
 * O que faz: converte a largura do impulso (us) no valor de duty (passos do timer).
 * Parâmetros: pulse - largura do impulso em microssegundos.
 * Retorno: duty em passos do timer (0..16383).
 * Conta: duty = pulse * 2^BITS / PERIOD_US, com + PERIOD_US/2 para arredondar
 *        ao inteiro mais próximo em vez de cortar as casas decimais.
 */
static uint32_t pulse_to_duty(unsigned pulse)
{
    return (pulse * (1U << BITS) + PERIOD_US/2) / PERIOD_US;    // regra de três com arredondamento
}

/*
 * servo_init
 * O que faz: valida a configuração recebida, configura o timer do LEDC para
 *            50 Hz / 14 bits e um canal PWM por servo, cada um no seu pino e a
 *            começar no seu impulso inicial.
 * Parâmetros:
 *   channels      - array com a configuração de cada servo (gpio, min_us, max_us, initial_us).
 *   channel_count - quantos servos há no array (1 a SOC_LEDC_CHANNEL_NUM).
 * Retorno: ESP_OK se tudo correu bem; ESP_ERR_INVALID_STATE se já foi inicializado;
 *          ESP_ERR_INVALID_ARG se a configuração for inválida; o código de erro
 *          do LEDC se o hardware falhar.
 * Passos:
 *   1. Verificar que ainda não foi inicializado e que o nº de canais é válido.
 *   2. Validar cada canal (pino de saída válido, limites coerentes, pinos repetidos)
 *      ANTES de mexer no hardware.
 *   3. Configurar o timer com ledc_timer_config().
 *   4. Configurar cada canal com ledc_channel_config(); se um falhar, parar os
 *      canais já configurados e devolver o erro.
 *   5. Guardar o nº de canais e devolver ESP_OK.
 */
esp_err_t servo_init(const servo_channel_config_t *channels, unsigned channel_count)
{
    // Passo 1: não deixar inicializar duas vezes e verificar o nº de canais
    ESP_RETURN_ON_FALSE(!num_channels, ESP_ERR_INVALID_STATE, "SERVO", "Servo already initialized");
    ESP_RETURN_ON_FALSE(channels && channel_count > 0 && channel_count <= SOC_LEDC_CHANNEL_NUM,
                        ESP_ERR_INVALID_ARG, "SERVO", "Invalid PWM channel count: %u", channel_count);

    // Passo 2: validar todos os canais antes de configurar o hardware
    for (unsigned i = 0; i < channel_count; i++) {
        const servo_channel_config_t *c = &channels[i];     // configuração do canal i
        // o pino tem de poder ser usado como saída
        ESP_RETURN_ON_FALSE(GPIO_IS_VALID_OUTPUT_GPIO(c->gpio), ESP_ERR_INVALID_ARG, "SERVO",
                            "Invalid output GPIO%d for channel %u", c->gpio, i);
        // 0 < min < max < período, e o impulso inicial tem de estar entre min e max
        ESP_RETURN_ON_FALSE(c->min_us > 0 && c->min_us < c->max_us && c->max_us < PERIOD_US &&
                            c->initial_us >= c->min_us && c->initial_us <= c->max_us,
                            ESP_ERR_INVALID_ARG, "SERVO", "Invalid pulse limits or initial pulse for channel %u", i);
        // o pino não pode repetir o de um canal anterior (j < i)
        for (unsigned j = 0; j < i; j++) {
            ESP_RETURN_ON_FALSE(c->gpio != channels[j].gpio, ESP_ERR_INVALID_ARG, "SERVO",
                                "Duplicate GPIO%d", c->gpio);
        }
    }

    // Passo 3: configuração do timer (frequência e resolução, comuns a todos os canais)
    ledc_timer_config_t t = {
        .speed_mode = MODE, .timer_num = LEDC_TIMER_0,      // modo low speed; usa o timer 0 do LEDC
        .duty_resolution = BITS, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK    // 14 bits; 50 Hz; o
                                                            // ESP-IDF escolhe sozinho a fonte de relógio
    };
    // aplica a configuração do timer; se falhar, imprime a mensagem e sai de servo_init com o erro
    ESP_RETURN_ON_ERROR(ledc_timer_config(&t), "SERVO", "Failed to configure 50 Hz PWM timer");

    // Passo 4: configurar um canal PWM por servo
    for (unsigned i = 0; i < channel_count; i++) {
        ledc_channel_config_t c = {
            .gpio_num = channels[i].gpio, .speed_mode = MODE, .channel = i,     // pino do servo i;
                                                                                // canal LEDC número i
            .timer_sel = LEDC_TIMER_0, .duty = pulse_to_duty(channels[i].initial_us)    // timer 0 (50 Hz);
                                                                                // começa no impulso inicial
        };
        // aplica a configuração do canal; a partir daqui o pino já está a gerar o PWM
        esp_err_t err = ledc_channel_config(&c);
        if (err != ESP_OK) {
            ESP_LOGE("SERVO", "Failed to configure PWM channel %u (GPIO%d): %s", i, c.gpio_num, esp_err_to_name(err));
            // Se falhar, pára os canais já configurados (0..i-1) para não ficarem a gerar PWM
            for (unsigned j = 0; j < i; j++) {
                esp_err_t cleanup = ledc_stop(MODE, j, 0);  // pára o canal j e deixa o pino a 0
                if (cleanup != ESP_OK)
                    ESP_LOGE("SERVO", "Failed to stop PWM channel %u: %s", j, esp_err_to_name(cleanup));
            }
            return err;
        }
        config[i] = channels[i];    // guarda a configuração para servo_set_us validar os limites
    }

    // Passo 5: só agora marca o driver como inicializado
    num_channels = channel_count;
    return ESP_OK;
}

/*
 * servo_set_us
 * O que faz: muda a posição de um servo, alterando a largura do impulso PWM.
 * Parâmetros:
 *   channel - servo a mexer: 0 a num_channels-1 (a ordem do array dado a servo_init).
 *   pulse   - largura do impulso em microssegundos, dentro dos limites min_us..max_us
 *             desse canal.
 * Retorno: ESP_OK se a posição foi aplicada; ESP_ERR_INVALID_STATE se servo_init
 *          ainda não correu; ESP_ERR_INVALID_ARG se o canal ou o impulso forem
 *          inválidos; o código de erro do LEDC se este falhar.
 * Passos:
 *   1. Verificar que o driver foi inicializado e que o canal e o impulso são válidos
 *      (senão sai com erro, sem mexer o servo).
 *   2. Calcular o novo duty e escrevê-lo no canal com ledc_set_duty().
 *   3. Aplicar esse duty com ledc_update_duty() (só aqui é que o sinal muda).
 *   4. Devolver ESP_OK.
 */
esp_err_t servo_set_us(unsigned channel, unsigned pulse)
{
    // Passo 1: validar estado e argumentos. Os limites de cada canal protegem o
    // servo de ser empurrado contra o batente mecânico.
    ESP_RETURN_ON_FALSE(num_channels, ESP_ERR_INVALID_STATE, "SERVO", "Servo not initialized");
    ESP_RETURN_ON_FALSE(channel < num_channels, ESP_ERR_INVALID_ARG, "SERVO",
                        "Invalid channel %u (configured channels: %u)", channel, num_channels);
    ESP_RETURN_ON_FALSE(pulse >= config[channel].min_us && pulse <= config[channel].max_us,
                        ESP_ERR_INVALID_ARG, "SERVO", "Pulse %u us outside channel %u limits (%u-%u us)",
                        pulse, channel, config[channel].min_us, config[channel].max_us);
    // Passo 2: converter us em duty e guardar o novo valor no canal (ainda não aplicado ao pino)
    ESP_RETURN_ON_ERROR(ledc_set_duty(MODE, channel, pulse_to_duty(pulse)), "SERVO", "Failed to set PWM duty on channel %u (pulse=%u us)", channel, pulse);
    // Passo 3: aplicar o novo duty; o pino passa a gerar o impulso com a nova largura
    ESP_RETURN_ON_ERROR(ledc_update_duty(MODE, channel), "SERVO", "Failed to update PWM duty on channel %u", channel);
    // Passo 4: posição aplicada com sucesso
    return ESP_OK;
}