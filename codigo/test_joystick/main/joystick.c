#include "joystick.h"
#include "esp_adc/adc_oneshot.h"

static adc_oneshot_unit_handle_t adc;
static const adc_channel_t channels[] = {
    ADC_CHANNEL_0, ADC_CHANNEL_1, ADC_CHANNEL_2, ADC_CHANNEL_3
};

esp_err_t joystick_init(void)
{
    adc_oneshot_unit_init_cfg_t adc_config = { .unit_id = ADC_UNIT_1 };
    esp_err_t err = adc_oneshot_new_unit(&adc_config, &adc);
    if (err != ESP_OK) return err;
    adc_oneshot_chan_cfg_t chan_config = {
        .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12
    };
    for (int i = 0; i < 4; i++) {
        err = adc_oneshot_config_channel(adc, channels[i], &chan_config);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

esp_err_t joystick_read(int values[4])
{
	// for i in arraylen(channels)
    for (int i = 0; i < (sizeof channels / sizeof channels[0]); i++) {
        esp_err_t err = adc_oneshot_read(adc, channels[i], &values[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
