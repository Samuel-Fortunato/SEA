#pragma once
#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"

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
 * @param adc_channels Array de canais ADC1, na ordem dos eixos pretendida
 * @param axis_count Numero de eixos (canais distintos)
 * @param filter_samples Numero de amostras da média móvel (>= 1)
 * @return ESP_OK se ok, erro se houver problema a configurar algo ou falta de memória
 * @note Os canais são copiados e a janela é alocada uma vez no init.
 */
esp_err_t joystick_init(const adc_channel_t *adc_channels, unsigned axis_count, unsigned filter_samples);
/**
 * @brief Lê valores dos canais configurados com joystick_init(), sem filtragem nem calibração, e coloca na array values
 *
 * @param values Array de output com espaço para axis_count valores
 * @return ESP_OK se tudo bem, senão erro.
 */
esp_err_t joystick_read(int *values);
/**
 * @brief Reads the joystick axes and applies the moving average configured in joystick_init().
 *
 * @param[out] raw Array receiving the raw joystick readings.
 * @param[out] filtered Array receiving the filtered joystick readings.
 * @return ESP_OK on success, or an error code if reading fails.
 * @note Both arrays must have space for axis_count values. Called by one sampling task.
 */
esp_err_t joystick_read_filtered(int *raw, int *filtered);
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
