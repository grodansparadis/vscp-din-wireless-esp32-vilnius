/*
  adc_input.c - The four A/D channels of the Vilnius module

  The channels are read with the ADC1 oneshot driver (ADC2 can not be used
  together with Wi-Fi on all chips), at 12 dB attenuation, and turned into
  millivolts with the chip calibration (curve or line fitting) when the chip
  has it. Each reading is the mean of a few conversions.

  The voltage at the module input is the voltage at the pin times the input
  divider (menuconfig, default 2: 0-5 V in gives 0-2.5 V at the pin).

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2026-2027 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <esp_adc/adc_cali.h>
#include <esp_adc/adc_cali_scheme.h>
#include <esp_adc/adc_oneshot.h>
#include <esp_log.h>
#include <sdkconfig.h>
#include <soc/soc_caps.h>

#include "vilnius.h"

static const char *TAG = "adc";

#define ADC_SAMPLES   8              // Conversions per reading
#define ADC_ATTEN     ADC_ATTEN_DB_12 // About 0-3.1 V at the pin
#define ADC_FALLBACK_MV 3100          // Full scale without calibration

static const int s_gpio[VILNIUS_AD_CHANNELS] = {
  CONFIG_VILNIUS_AD0_GPIO,
  CONFIG_VILNIUS_AD1_GPIO,
  CONFIG_VILNIUS_AD2_GPIO,
  CONFIG_VILNIUS_AD3_GPIO,
};

static adc_oneshot_unit_handle_t s_unit;
static adc_channel_t s_chan[VILNIUS_AD_CHANNELS];
static adc_cali_handle_t s_cali[VILNIUS_AD_CHANNELS];
static int s_ok[VILNIUS_AD_CHANNELS];

static adc_cali_handle_t
cali_create(adc_channel_t chan)
{
  adc_cali_handle_t handle = NULL;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
  adc_cali_curve_fitting_config_t cfg = {
    .unit_id  = ADC_UNIT_1,
    .chan     = chan,
    .atten    = ADC_ATTEN,
    .bitwidth = ADC_BITWIDTH_DEFAULT,
  };
  if (ESP_OK == adc_cali_create_scheme_curve_fitting(&cfg, &handle)) {
    return handle;
  }
#endif
#if ADC_CALI_SCHEME_LINE_FITTING_SUPPORTED
  adc_cali_line_fitting_config_t lcfg = {
    .unit_id  = ADC_UNIT_1,
    .atten    = ADC_ATTEN,
    .bitwidth = ADC_BITWIDTH_DEFAULT,
  };
  if (ESP_OK == adc_cali_create_scheme_line_fitting(&lcfg, &handle)) {
    return handle;
  }
#endif
  (void) chan;
  return NULL;
}

int
adc_input_init(void)
{
  adc_oneshot_unit_init_cfg_t unit_cfg = { .unit_id = ADC_UNIT_1 };
  if (ESP_OK != adc_oneshot_new_unit(&unit_cfg, &s_unit)) {
    ESP_LOGE(TAG, "ADC1 could not be set up");
    return -1;
  }

  adc_oneshot_chan_cfg_t chan_cfg = { .atten = ADC_ATTEN, .bitwidth = ADC_BITWIDTH_DEFAULT };
  int rv                          = 0;

  for (int ch = 0; ch < VILNIUS_AD_CHANNELS; ch++) {
    s_ok[ch] = 0;
    if (s_gpio[ch] < 0) {
      ESP_LOGI(TAG, "A/D channel %d: no GPIO", ch);
      continue;
    }
    adc_unit_t unit;
    if ((ESP_OK != adc_oneshot_io_to_channel(s_gpio[ch], &unit, &s_chan[ch])) || (ADC_UNIT_1 != unit)) {
      ESP_LOGE(TAG, "A/D channel %d: GPIO%d is not an ADC1 pin", ch, s_gpio[ch]);
      rv = -1;
      continue;
    }
    if (ESP_OK != adc_oneshot_config_channel(s_unit, s_chan[ch], &chan_cfg)) {
      ESP_LOGE(TAG, "A/D channel %d: GPIO%d could not be set up", ch, s_gpio[ch]);
      rv = -1;
      continue;
    }
    s_cali[ch] = cali_create(s_chan[ch]);
    s_ok[ch]   = 1;
    ESP_LOGI(TAG,
             "A/D channel %d: GPIO%d (ADC1 channel %d)%s",
             ch,
             s_gpio[ch],
             (int) s_chan[ch],
             s_cali[ch] ? "" : ", not calibrated");
  }
  return rv;
}

int
adc_input_read_mv(int ch)
{
  if ((ch < 0) || (ch >= VILNIUS_AD_CHANNELS) || !s_ok[ch]) {
    return -1;
  }

  int sum = 0;
  for (int i = 0; i < ADC_SAMPLES; i++) {
    int raw;
    if (ESP_OK != adc_oneshot_read(s_unit, s_chan[ch], &raw)) {
      return -1;
    }
    sum += raw;
  }
  int raw = sum / ADC_SAMPLES;

  int mv;
  if ((NULL == s_cali[ch]) || (ESP_OK != adc_cali_raw_to_voltage(s_cali[ch], raw, &mv))) {
    mv = (raw * ADC_FALLBACK_MV) / ((1 << SOC_ADC_RTC_MAX_BITWIDTH) - 1);
  }

  // The voltage at the module input
  return (int) (((int64_t) mv * CONFIG_VILNIUS_AD_DIVIDER_X1000) / 1000);
}
