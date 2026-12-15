/*
 * rx_settings.h - configuração persistente do RX (módulo de atuação).
 *
 * Responsabilidade (Diogo-tarefas.md, ponto 3):
 *   valores iniciais (defaults), validação, carregamento e gravação na NVS da
 *   configuração RX: 4 servos (min/centro/max/inversão), 6 curvas e a matriz de
 *   mixing 4x6. A struct rx_settings_t está em control_types.h (contrato comum).
 *
 * Quem usa:
 *   - main.c: rx_settings_load() no arranque (depois de a NVS estar inicializada).
 *   - task_actuation.c: rx_settings_valid() e rx_settings_save() ao receber CONFIG_SET.
 *
 * Esta camada NÃO apaga a NVS em caso de erro (contratos-firmware.md).
 */
#pragma once
#include "control_types.h"
#include "esp_err.h"

/*
 * RX_SERVO_SAFE_MIN_US / RX_SERVO_SAFE_MAX_US
 * Limites físicos seguros e FIXOS do pulso PWM, em microssegundos. O main.c
 * passa-os ao driver servo (servo_init) como min_us/max_us de cada canal, por
 * isso o driver recusa qualquer pulso fora deles. Os limites configuráveis
 * (min_us/max_us de cada servo em rx_settings_t) têm de ficar dentro destes.
 * Limites mecânicos medidos no painel e confirmados a 15/12/2026 (500-2500 us,
 * centro 1500 us). Se a mecânica mudar, voltar a medir e ajustar aqui.
 */
#define RX_SERVO_SAFE_MIN_US 500
#define RX_SERVO_SAFE_MAX_US 2500

/**
 * @brief Preenche a configuração com os valores iniciais (não acede à NVS).
 * @param[out] config Configuração a preencher (NULL é ignorado).
 * @note Servos 500/1500/2500 us sem inversão; curvas lineares (intensidade 0);
 * mixing: servo 1 = +Roll, servo 2 = -Roll, servo 3 = +Pitch, servo 4 = +Yaw.
 * AUX, Flaps e Gear ficam a 0 no mixing inicial (Flaps/Gear desligados valem
 * -CONTROL_MAX e iam introduzir um offset nos servos).
 */
void rx_settings_defaults(rx_settings_t *config);

/**
 * @brief Valida a semântica da configuração (limites seguros, enums, etc.).
 * @param config Configuração a validar.
 * @return true se válida; false se inválida ou NULL.
 * @note Regras: RX_SERVO_SAFE_MIN_US <= min < center < max <= RX_SERVO_SAFE_MAX_US;
 * tipo de curva conhecido e intensidade 0-100. Qualquer coeficiente int16 de
 * mixing é aceite, porque a atuação satura sempre o resultado.
 */
bool rx_settings_valid(const rx_settings_t *config);

/**
 * @brief Carrega a configuração guardada na NVS.
 * @param[out] config Configuração lida, ou defaults se ainda não houver nenhuma guardada.
 * @return ESP_OK se bem sucedido; ESP_ERR_INVALID_ARG se NULL ou se a guardada
 * for inválida; ESP_ERR_INVALID_SIZE se o tamanho não corresponder; outro erro da NVS.
 * @note Inicializar a NVS antes (radio_init() já o faz). Sem configuração
 * guardada, devolve os defaults sem escrever na flash. Em caso de erro não altera config.
 */
esp_err_t rx_settings_load(rx_settings_t *config);

/**
 * @brief Valida e grava a configuração completa na NVS.
 * @param config Configuração a gravar.
 * @return ESP_OK após gravação (commit); ESP_ERR_INVALID_ARG se inválida; ou erro da NVS.
 * @note Inicializar a NVS antes. Não apaga a NVS automaticamente. Chamado pela
 * task de atuação, que é a única dona de ctx->config depois do arranque.
 */
esp_err_t rx_settings_save(const rx_settings_t *config);
