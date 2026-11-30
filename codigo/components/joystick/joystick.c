#include "joystick.h"
#include "esp_check.h"
#include "esp_adc/adc_oneshot.h"

#define CAL_STEP 10
#define FILTER_SAMPLES 10

static adc_oneshot_unit_handle_t adc;
static const adc_channel_t channels[] = {
	ADC_CHANNEL_0, ADC_CHANNEL_1, ADC_CHANNEL_2, ADC_CHANNEL_3
};

esp_err_t joystick_init(void)
{
	// Config ADC and channels
	adc_oneshot_unit_init_cfg_t adc_config = { .unit_id = ADC_UNIT_1 };
	ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&adc_config, &adc), "JOYSTICK", "Failed to initialize ADC unit 1");
	adc_oneshot_chan_cfg_t chan_config = {
		.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12
	};
	for (int i = 0; i < 4; i++) {
		ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(adc, channels[i], &chan_config),
							"JOYSTICK", "Failed to configure ADC channel %d (axis %d)", channels[i], i);
	}
	return ESP_OK;
}

esp_err_t joystick_read(int values[4])
{
	// for i in arraylen(channels)
	for (int i = 0; i < (sizeof channels / sizeof channels[0]); i++) {
		// Faz leitura e coloca em values[i]
		ESP_RETURN_ON_ERROR(adc_oneshot_read(adc, channels[i], &values[i]),
							"JOYSTICK", "Failed to read ADC channel %d (axis %d)", channels[i], i);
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


// Aplica filtro de média móvel com FILTER_SAMPLES amostras
// Guarda o valor raw e o filtrado
esp_err_t joystick_read_filtered(int raw[JOYSTICK_AXES],
											int filtered[JOYSTICK_AXES])
{
	// One moving-average window per axis; only the sampling task calls this.
	static int history[FILTER_SAMPLES][JOYSTICK_AXES];
	static int sum[JOYSTICK_AXES];
	static unsigned head, count;

	esp_err_t err = joystick_read(raw);
	if (err != ESP_OK) return err;

	if (count < FILTER_SAMPLES)
		count++;

	for (int i = 0; i < JOYSTICK_AXES; i++) {
		sum[i] -= history[head][i];
		history[head][i] = raw[i];
		sum[i] += raw[i];
		filtered[i] = (sum[i] + count / 2) / count;
	}

	head = (head + 1) % FILTER_SAMPLES;
	return ESP_OK;
}
