/*
 * servo.c - driver dos 4 servos SG90 (ESP32-C6, ESP-IDF).
 *
 * Usa o periférico LEDC do ESP32-C6, que gera sinais PWM em hardware: depois de
 * configurado, o sinal continua a ser gerado sozinho, sem o CPU ter de fazer nada.
 *
 * Organização do LEDC usada aqui:
 *   - 1 timer (LEDC_TIMER_0) define a frequência (50 Hz) e a resolução (14 bits).
 *   - 4 canais (0..3), todos ligados a esse timer; cada canal tem o seu pino
 *     (GPIO20..23) e o seu duty (largura do impulso) independente.
 *
 * Conta principal: o período é 20 ms = 20000 us e a resolução é 14 bits, ou seja,
 * o período está dividido em 2^14 = 16384 passos. Cada passo vale
 * 20000 / 16384 = ~1,22 us. Um impulso de 1500 us corresponde então a
 * 1500 * 16384 / 20000 = ~1229 passos (é este número, o "duty", que o LEDC recebe).
 */

#include <stdint.h>         // tipo uint32_t (inteiro sem sinal de 32 bits), usado para o duty
#include "servo.h"          // declarações públicas deste driver (servo_init, servo_set_us)
#include "driver/ledc.h"    // driver LEDC do ESP-IDF: ledc_timer_config, ledc_channel_config,
                            // ledc_set_duty, ledc_update_duty e os tipos/constantes LEDC_*
#include "esp_check.h"      // macros ESP_RETURN_ON_ERROR e ESP_RETURN_ON_FALSE: se algo falhar,
                            // imprimem uma mensagem de erro e saem da função com esse erro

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
 * pulse_to_duty
 * O que faz: converte uma largura de impulso em microssegundos no valor de
 *            "duty" (número de passos do LEDC) que produz esse impulso.
 * Parâmetros:
 *   pulse - largura do impulso em microssegundos (ex.: 1500).
 * Retorno: o duty correspondente, entre 0 e 16384 (ex.: 1500 us -> 1229).
 * Passos:
 *   1. (1U << BITS) = 2^14 = 16384 passos por período.
 *   2. pulse * 16384 / 20000 é a regra de três: "se 20000 us são 16384 passos,
 *      pulse us são quantos passos?".
 *   3. Somar PERIOD_US/2 antes de dividir serve para arredondar ao inteiro mais
 *      próximo em vez de cortar as casas decimais.
 * static: esta função só é visível dentro deste ficheiro (é auxiliar, não faz
 * parte da interface do driver).
 */
static uint32_t pulse_to_duty(unsigned pulse)
{
    return (pulse * (1U << BITS) + PERIOD_US/2) / PERIOD_US;    // regra de três com arredondamento
}

/*
 * servo_init
 * O que faz: configura o timer do LEDC para 50 Hz / 14 bits e os 4 canais PWM
 *            nos pinos GPIO20..23, todos a começar com 1500 us (servo ao centro).
 * Parâmetros: nenhum.
 * Retorno: ESP_OK se tudo correu bem; o código de erro do LEDC se algo falhar.
 * Passos:
 *   1. Preencher a configuração do timer e aplicá-la com ledc_timer_config().
 *   2. Para cada um dos 4 servos (i = 0..3), preencher a configuração do canal
 *      i (pino 20+i, ligado ao timer 0, duty inicial de 1500 us) e aplicá-la
 *      com ledc_channel_config().
 *   3. Devolver ESP_OK.
 */
esp_err_t servo_init(void)
{
    // Passo 1: configuração do timer (frequência e resolução, comuns aos 4 canais)
    ledc_timer_config_t t = {
        .speed_mode = MODE, .timer_num = LEDC_TIMER_0,      // modo low speed; usa o timer 0 do LEDC
        .duty_resolution = BITS, .freq_hz = 50, .clk_cfg = LEDC_AUTO_CLK    // 14 bits; 50 Hz; o
                                                            // ESP-IDF escolhe sozinho a fonte de relógio
    };
    // aplica a configuração do timer; se falhar, imprime a mensagem e sai de servo_init com o erro
    ESP_RETURN_ON_ERROR(ledc_timer_config(&t), "SERVO", "Failed to configure 50 Hz PWM timer");

    // Passo 2: configurar um canal PWM por servo (i = 0, 1, 2, 3)
    for (int i = 0; i < 4; i++) {
        ledc_channel_config_t c = {
            .gpio_num = 20+i, .speed_mode = MODE, .channel = i,     // pino GPIO20+i; modo low speed;
                                                                    // canal LEDC número i
            .timer_sel = LEDC_TIMER_0, .duty = pulse_to_duty(1500)  // usa o timer 0 (50 Hz) configurado
                                                                    // acima; começa a 1500 us (centro)
        };
        // aplica a configuração do canal; a partir daqui o pino já está a gerar o PWM.
        // Se falhar, imprime qual canal/pino falhou e sai de servo_init com o erro
        ESP_RETURN_ON_ERROR(ledc_channel_config(&c), "SERVO", "Failed to configure PWM channel %d (GPIO%d)", i, c.gpio_num);
    }

    // Passo 3: tudo configurado com sucesso
    return ESP_OK;
}

/*
 * servo_set_us
 * O que faz: muda a posição de um servo, alterando a largura do impulso PWM.
 * Parâmetros:
 *   channel - servo a mexer: 0 a 3 (pino GPIO20 + channel).
 *   pulse   - largura do impulso em microssegundos: 500 a 2500 (1500 = centro).
 * Retorno: ESP_OK se a posição foi aplicada; ESP_ERR_INVALID_ARG se os valores
 *          estiverem fora dos limites; o código de erro do LEDC se este falhar.
 * Passos:
 *   1. Verificar se o canal e a largura são válidos (senão sai com erro, sem mexer o servo).
 *   2. Calcular o novo duty e escrevê-lo no canal com ledc_set_duty().
 *   3. Aplicar esse duty com ledc_update_duty() (só aqui é que o sinal muda).
 *   4. Devolver ESP_OK.
 */
esp_err_t servo_set_us(unsigned channel, unsigned pulse)
{
    // Passo 1: validar argumentos. Se a condição for falsa, imprime a mensagem e
    // devolve ESP_ERR_INVALID_ARG. Os limites 500..2500 us protegem o servo de
    // ser empurrado contra o batente mecânico.
    ESP_RETURN_ON_FALSE(channel < 4 && pulse >= 500 && pulse <= 2500, ESP_ERR_INVALID_ARG, "SERVO",
                        "Invalid channel %u or pulse %u us (expected channel 0-3, pulse 500-2500 us)", channel, pulse);
    // Passo 2: converter us em duty e guardar o novo valor no canal (ainda não aplicado ao pino)
    ESP_RETURN_ON_ERROR(ledc_set_duty(MODE, channel, pulse_to_duty(pulse)), "SERVO", "Failed to set PWM duty on channel %u (pulse=%u us)", channel, pulse);
    // Passo 3: aplicar o novo duty; o pino passa a gerar o impulso com a nova largura
    ESP_RETURN_ON_ERROR(ledc_update_duty(MODE, channel), "SERVO", "Failed to update PWM duty on channel %u", channel);
    // Passo 4: posição aplicada com sucesso
    return ESP_OK;
}
