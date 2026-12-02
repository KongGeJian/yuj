#include "hal_power.h"

#include "board.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"

static const char *TAG = "hal_power";

#define BAT_ADC_UNIT     ADC_UNIT_1
#define BAT_ADC_CHANNEL  ADC_CHANNEL_0 /* GPIO1 = ADC1_CH0 */
#define BAT_ADC_ATTEN    ADC_ATTEN_DB_12
#define BAT_ADC_BITWIDTH ADC_BITWIDTH_12

static adc_oneshot_unit_handle_t s_unit;
static adc_cali_handle_t s_cali;
static bool s_cali_ok;

esp_err_t core_power_init(void)
{
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = BAT_ADC_UNIT,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit_cfg, &s_unit), TAG, "adc unit");

    adc_oneshot_chan_cfg_t ch_cfg = {
        .atten = BAT_ADC_ATTEN,
        .bitwidth = BAT_ADC_BITWIDTH,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_unit, BAT_ADC_CHANNEL, &ch_cfg), TAG, "adc channel");

    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id = BAT_ADC_UNIT,
        .chan = BAT_ADC_CHANNEL,
        .atten = BAT_ADC_ATTEN,
        .bitwidth = BAT_ADC_BITWIDTH,
    };
    s_cali_ok = (adc_cali_create_scheme_curve_fitting(&cali_cfg, &s_cali) == ESP_OK);

    ESP_LOGI(TAG, "battery ADC ready on GPIO%d (%s)", BOARD_BAT_PIN_ADC, s_cali_ok ? "curve fitting" : "raw ratio");
    return ESP_OK;
}

esp_err_t power_read_battery_raw(int *raw)
{
    if (!s_unit) {
        return ESP_ERR_INVALID_STATE;
    }
    return adc_oneshot_read(s_unit, BAT_ADC_CHANNEL, raw);
}

esp_err_t power_read_battery_mv(int *battery_mv)
{
    int raw = 0;
    ESP_RETURN_ON_ERROR(power_read_battery_raw(&raw), TAG, "adc read");

    int adc_mv;
    if (s_cali_ok) {
        ESP_RETURN_ON_ERROR(adc_cali_raw_to_voltage(s_cali, raw, &adc_mv), TAG, "cali");
    } else {
        adc_mv = raw * 3100 / 4095;
    }
    /* 未做单点校准：8.4V→1.518V、6.0V→1.084V（pcb.md §2.3.2），首件实测后修正 */
    *battery_mv = adc_mv * (BOARD_BAT_DIV_TOP_OHM + BOARD_BAT_DIV_BOT_OHM) / BOARD_BAT_DIV_BOT_OHM;
    return ESP_OK;
}
