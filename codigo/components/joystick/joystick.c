#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "joystick.h"
#include "esp_check.h"
#include "soc/soc_caps.h"

#define CAL_STEP 10

static adc_oneshot_unit_handle_t adc;
static int *history;
static unsigned window_size, num_axes;
static adc_channel_t channels[SOC_ADC_CHANNEL_NUM(0)];
static int sum[SOC_ADC_CHANNEL_NUM(0)];

esp_err_t joystick_init(const adc_channel_t *adc_channels, unsigned axis_count, unsigned filter_samples)
{
	ESP_RETURN_ON_FALSE(!adc && !history, ESP_ERR_INVALID_STATE, "JOYSTICK", "Joystick already initialized");
	ESP_RETURN_ON_FALSE(adc_channels && axis_count > 0 && axis_count <= SOC_ADC_CHANNEL_NUM(0),
						ESP_ERR_INVALID_ARG, "JOYSTICK", "Invalid ADC axis count: %u", axis_count);
	for (unsigned i = 0; i < axis_count; i++) {
		ESP_RETURN_ON_FALSE((unsigned)adc_channels[i] < SOC_ADC_CHANNEL_NUM(0), ESP_ERR_INVALID_ARG,
							"JOYSTICK", "Invalid ADC1 channel %d", adc_channels[i]);
		for (unsigned j = 0; j < i; j++) {
			ESP_RETURN_ON_FALSE(adc_channels[i] != adc_channels[j], ESP_ERR_INVALID_ARG,
								"JOYSTICK", "Duplicate ADC1 channel %d", adc_channels[i]);
		}
	}
	// Impede overflow da soma (incluindo o arredondamento) e da alocação
	ESP_RETURN_ON_FALSE(filter_samples > 0 && filter_samples <= INT_MAX / (JOYSTICK_MAX + 1),
						ESP_ERR_INVALID_ARG, "JOYSTICK", "Invalid moving average sample count: %u", filter_samples);
	history = calloc(filter_samples, axis_count * sizeof(*history));
	ESP_RETURN_ON_FALSE(history, ESP_ERR_NO_MEM, "JOYSTICK", "Failed to allocate moving average window");
	esp_err_t ret;
	// Config ADC and channels
	adc_oneshot_unit_init_cfg_t adc_config = { .unit_id = ADC_UNIT_1 };
	ESP_GOTO_ON_ERROR(adc_oneshot_new_unit(&adc_config, &adc), fail, "JOYSTICK", "Failed to initialize ADC unit 1");
	adc_oneshot_chan_cfg_t chan_config = {
		.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12
	};
	for (unsigned i = 0; i < axis_count; i++) {
		ESP_GOTO_ON_ERROR(adc_oneshot_config_channel(adc, adc_channels[i], &chan_config), fail,
							"JOYSTICK", "Failed to configure ADC channel %d (axis %u)", adc_channels[i], i);
	}
	memcpy(channels, adc_channels, axis_count * sizeof(channels[0]));
	num_axes = axis_count;
	window_size = filter_samples;
	return ESP_OK;

fail:
	if (adc) {
		esp_err_t cleanup = adc_oneshot_del_unit(adc);
		if (cleanup == ESP_OK)
			adc = NULL;
		else
			ESP_LOGE("JOYSTICK", "Failed to release ADC unit: %s", esp_err_to_name(cleanup));
	}
	free(history);
	history = NULL;
	return ret;
}

esp_err_t joystick_read(int *values)
{
	ESP_RETURN_ON_FALSE(num_axes, ESP_ERR_INVALID_STATE, "JOYSTICK", "Joystick not initialized");
	ESP_RETURN_ON_FALSE(values, ESP_ERR_INVALID_ARG, "JOYSTICK", "NULL readings buffer");
	for (unsigned i = 0; i < num_axes; i++) {
		// Faz leitura e coloca em values[i]
		ESP_RETURN_ON_ERROR(adc_oneshot_read(adc, channels[i], &values[i]),
							"JOYSTICK", "Failed to read ADC channel %d (axis %u)", channels[i], i);
	}
	return ESP_OK;
}

// Clamp value entre lo and hi
static int clamp(int value, int lo, int hi)
{
	if (value < lo) return lo;
	if (value > hi) return hi;
	return value;
}

// Mete tudo nos valores iniciais
void joystick_calibration_reset(joystick_calibration_t *cal)
{
	*cal = (joystick_calibration_t) {
		.min = 0, .center = 2048, .max = JOYSTICK_MAX
	};
}

// De acordo com a tecla altera a calibração, clamped
void joystick_calibration_adjust(joystick_calibration_t *cal, char key)
{
	// Keep min < center < max so the mapping never divides by zero.
	switch (key) {
	case '1':
	case '3':
		cal->min = clamp(cal->min + (key == '1' ? -CAL_STEP : CAL_STEP),
							  0, cal->center - 1);
		break;
	case '4':
	case '6':
		cal->center = clamp(cal->center + (key == '4' ? -CAL_STEP : CAL_STEP),
								  cal->min + 1, cal->max - 1);
		break;
	case '7':
	case '9':
		cal->max = clamp(cal->max + (key == '7' ? -CAL_STEP : CAL_STEP),
							  cal->center + 1, JOYSTICK_MAX);
		break;
	}
}

// Aplica a calibração no struct cal e retorna valor calibrado
int joystick_calibration_apply(int raw, const joystick_calibration_t *cal)
{
	raw = clamp(raw, cal->min, cal->max);
	if (raw >= cal->center)
		return 2048 + (raw - cal->center) * 2047 / (cal->max - cal->center);
	return 2048 - (cal->center - raw) * 2048 / (cal->center - cal->min);
}


// Aplica filtro de média móvel com o numero de amostras configurado no init
// Guarda o valor raw e o filtrado
esp_err_t joystick_read_filtered(int *raw, int *filtered)
{
	// One moving-average window per axis; only the sampling task calls this.
	static unsigned head, count;

	ESP_RETURN_ON_FALSE(history && window_size, ESP_ERR_INVALID_STATE, "JOYSTICK", "Moving average not initialized");
	ESP_RETURN_ON_FALSE(raw && filtered && raw != filtered, ESP_ERR_INVALID_ARG, "JOYSTICK", "Invalid filter buffers");
	esp_err_t err = joystick_read(raw);
	if (err != ESP_OK) return err;

	if (count < window_size)
		count++;

	// Cada linha do circular buffer contém num_axes valores
	int *oldest = &history[head * num_axes];
	for (unsigned i = 0; i < num_axes; i++) {
		sum[i] -= oldest[i];
		oldest[i] = raw[i];
		sum[i] += raw[i];
		filtered[i] = (sum[i] + count / 2) / count;
	}

	head = (head + 1) % window_size;
	return ESP_OK;
}
