#pragma once
#include "esp_err.h"

#define JOYSTICK_AXES 4		/**< Numero de eixos nos joysticks (2*2 = 4) */
#define JOYSTICK_MAX 4095	/**< Valor maximo do ADC 12 bits */

/**
 * @brief Calibração de um eixo com minimo, centro e maximo
 *
 * @note min < center < max
 */
typedef struct {
	int min;
	int center;
	int max;
} joystick_calibration_t;

/**
 * @brief Configura e inicia o ADC e os respetivos canais para leitura dos eixos do joystick
 *
 * @return ESP_OK se ok, erro se houver problema a configurar algo
 */
esp_err_t joystick_init(void);
/**
 * @brief Lê valores dos canais configurados com joystick_init(), sem filtragem nem calibração, e coloca na array values
 *
 * @param values array de output
 * @return ESP_OK se tudo bem, senão erro.
 */
esp_err_t joystick_read(int values[JOYSTICK_AXES]);
/**
 * @brief Reads the joystick axes and applies a moving average filter.
 *
 * @param[out] raw Array receiving the raw joystick readings.
 * @param[out] filtered Array receiving the filtered joystick readings.
 * @return ESP_OK on success, or an error code if reading fails.
 */
esp_err_t joystick_read_filtered(int raw[JOYSTICK_AXES],
											int filtered[JOYSTICK_AXES]);
/**
 * @brief Reinicia os valores de calibração para os valores inicias
 *
 * @param cal Struct de calibração
 */
void joystick_calibration_reset(joystick_calibration_t *cal);
/**
 * @brief Ajusta a calibração com o numpad
 *
 * @param cal Struct de calibração
 * @param key Tecla do numpad clicada
 */
void joystick_calibration_adjust(joystick_calibration_t *cal, char key);
/**
 * @brief Aplica a calibração em memória ao valor raw fornecido
 *
 * @param raw Valor raw a calibrar
 * @param cal Struct de calibração
 * @return Valor calibrado
 */
int joystick_calibration_apply(int raw, const joystick_calibration_t *cal);
