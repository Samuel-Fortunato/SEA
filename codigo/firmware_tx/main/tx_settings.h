#pragma once
#include "control_types.h"
#include "esp_err.h"

/**
 * @brief Calibração de um eixo do joystick, em unidades ADC (0 a 4095).
 * @note min < center < max; a dead zone deve deixar curso útil em ambos os lados.
 */
typedef struct {
    uint16_t min, center, max;
    uint16_t dead_zone; /**< Margem em torno do centro calibrado, em unidades ADC. */
    bool inverted;     /**< Inverte o sentido do eixo. */
} tx_joystick_axis_config_t;

/**
 * @brief Calibração de um eixo de inclinação do IMU, em centigraus.
 */
typedef struct {
    uint16_t max_angle_cdeg; /**< Inclinação máxima: 1 a 9000 centigraus. */
    int16_t offset_cdeg;     /**< Offset: -18000 a 18000 centigraus. */
} tx_imu_axis_config_t;

/**
 * @brief Configuração local persistente do TX (sem o estado Flaps/Gear).
 */
typedef struct {
    control_mode_t mode;                               /**< Modo de controlo. */
    tx_joystick_axis_config_t axes[JOYSTICK_AXIS_COUNT]; /**< J1 X/Y, J2 X/Y. */
    tx_imu_axis_config_t imu[IMU_AXIS_COUNT];            /**< Roll e pitch. */
} tx_settings_t;

/**
 * @brief Preenche a configuração com os valores iniciais.
 * @param[out] config Configuração a preencher.
 * @note Não acede à NVS.
 */
void tx_settings_defaults(tx_settings_t *config);

/**
 * @brief Valida o modo e os parâmetros de calibração dos joysticks e do IMU.
 * @param config Configuração a validar.
 * @return true se válida, false caso contrário (incluindo NULL).
 */
bool tx_settings_valid(const tx_settings_t *config);

/**
 * @brief Carrega a configuração local da NVS.
 * @param[out] config Configuração lida ou valores iniciais se ainda não estiver guardada.
 * @return ESP_OK se bem sucedido; ESP_ERR_INVALID_ARG se inválida,
 * ESP_ERR_INVALID_SIZE se o tamanho não corresponder, ou outro erro da NVS.
 * @note Inicializar a NVS antes de chamar. Se não existir configuração guardada,
 * carrega os defaults sem escrever na flash. Em caso de erro, não altera config.
 */
esp_err_t tx_settings_load(tx_settings_t *config);

/**
 * @brief Valida e guarda a configuração completa na NVS.
 * @param config Configuração a guardar.
 * @return ESP_OK após gravação; ESP_ERR_INVALID_ARG se inválida, ou erro da NVS.
 * @note Inicializar a NVS antes de chamar. Guardar apenas após confirmação
 * do utilizador, fora do mutex do estado TX. Não apaga a NVS automaticamente.
 */
esp_err_t tx_settings_save(const tx_settings_t *config);
