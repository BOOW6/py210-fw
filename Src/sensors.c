#include "sensors.h"

#include "py32f0xx.h"
#include "settings.h"
#include "py32f0xx_ll_adc.h"
#include "py32f0xx_ll_bus.h"
#include "py32f0xx_ll_gpio.h"

static uint8_t g_first_conversion = 1u;
static int16_t g_temp_offset_c;
static int16_t g_temp_gain_permille = 1000;

#define TEMP_LUT_POINTS 10u
#define TEMP_LUT_STEP   455u /* 9 segments cover PA3 raw 0..4095 */

/* 10-point table over PA3 raw (step 455 counts), values are tip-sensor delta
   temperature in 0.1 C above the cold junction.
   Default slope is 0.3838 C/count (1 LSB = 3.3 V / 4096 = 0.8057 mV,
   / 221 = 3.646 uV, / 9.5 uV/C = 0.3838 C). Re-calibration only needs to
   replace these entries. */
static const int16_t k_tip_lut_x10[TEMP_LUT_POINTS] = {
    0, 1747, 3494, 5242, 6989, 8736, 10483, 12230, 13978, 15725
};

static int32_t div_s32_trunc(int32_t num, uint32_t den)
{
    if (num < 0) {
        return -(int32_t)((uint32_t)(-num) / den);
    }
    return (int32_t)((uint32_t)num / den);
}

static int32_t tip_delta_x10_from_lut(uint16_t pa3_raw)
{
    uint32_t idx;
    uint32_t rem;
    int32_t y0;
    int32_t y1;

    if (pa3_raw > 4095u) {
        pa3_raw = 4095u;
    }
    idx = (uint32_t)pa3_raw / TEMP_LUT_STEP;
    if (idx >= (TEMP_LUT_POINTS - 1u)) {
        idx = TEMP_LUT_POINTS - 2u;
    }
    rem = (uint32_t)pa3_raw - idx * TEMP_LUT_STEP;
    if (rem > TEMP_LUT_STEP) {
        rem = TEMP_LUT_STEP;
    }
    y0 = k_tip_lut_x10[idx];
    y1 = k_tip_lut_x10[idx + 1u];
    return y0 + (int32_t)(((uint32_t)(y1 - y0) * rem) / TEMP_LUT_STEP);
}

static void delay_loop(uint32_t count)
{
    while (count--) {
        __NOP();
    }
}

static int adc_convert(uint32_t channel, uint16_t *out, int first)
{
    uint32_t timeout;

    /* PY32F002A write-protects CHSELR while ADEN=1 and may auto-clear ADEN
       after a conversion. Disable, select channel, enable, settle, start. */
    if (LL_ADC_IsEnabled(ADC1) != 0u) {
        CLEAR_BIT(ADC1->CR, ADC_CR_ADEN);
        delay_loop(500u);
    }

    LL_ADC_REG_SetSequencerChannels(ADC1, channel);
    LL_ADC_Enable(ADC1);
    delay_loop(first ? 50000u : 2000u);

    LL_ADC_ClearFlag_EOC(ADC1);
    LL_ADC_ClearFlag_EOS(ADC1);
    LL_ADC_REG_StartConversion(ADC1);

    timeout = 500000u;
    while (timeout-- != 0u) {
        if (LL_ADC_IsActiveFlag_EOC(ADC1) != 0u) {
            *out = LL_ADC_REG_ReadConversionData12(ADC1);
            LL_ADC_ClearFlag_EOC(ADC1);
            LL_ADC_ClearFlag_EOS(ADC1);
            return 1;
        }
    }
    return 0;
}

static int read_average(uint32_t channel, uint32_t samples, uint32_t shift,
                        uint16_t *out)
{
    uint32_t sum = 0u;
    uint32_t i;

    for (i = 0u; i < samples; i++) {
        uint16_t value = 0u;
        if (adc_convert(channel, &value, g_first_conversion) == 0) {
            return 0;
        }
        g_first_conversion = 0u;
        sum += value;
    }
    *out = (uint16_t)(sum >> shift);
    return 1;
}

void sensors_set_calibration(int16_t offset_c, int16_t gain_permille)
{
    if (offset_c < SETTINGS_MIN_OFFSET_C) {
        offset_c = SETTINGS_MIN_OFFSET_C;
    } else if (offset_c > SETTINGS_MAX_OFFSET_C) {
        offset_c = SETTINGS_MAX_OFFSET_C;
    }
    if (gain_permille < SETTINGS_MIN_GAIN_PERMILLE) {
        gain_permille = SETTINGS_MIN_GAIN_PERMILLE;
    } else if (gain_permille > SETTINGS_MAX_GAIN_PERMILLE) {
        gain_permille = SETTINGS_MAX_GAIN_PERMILLE;
    }
    g_temp_offset_c = offset_c;
    g_temp_gain_permille = gain_permille;
}

void sensors_init(void)
{
    LL_GPIO_InitTypeDef gpio = {0};
    LL_ADC_InitTypeDef adc_init = {0};
    LL_ADC_REG_InitTypeDef reg_init = {0};
    uint32_t timeout = 500000u;

    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_ADC1);
    delay_loop(2000u);

    gpio.Pin = LL_GPIO_PIN_3 | LL_GPIO_PIN_4;
    gpio.Mode = LL_GPIO_MODE_ANALOG;
    gpio.Pull = LL_GPIO_PULL_NO;
    LL_GPIO_Init(GPIOA, &gpio);

    if (LL_ADC_IsEnabled(ADC1) != 0u) {
        CLEAR_BIT(ADC1->CR, ADC_CR_ADEN);
        delay_loop(2000u);
    }

    LL_ADC_SetCommonPathInternalCh(__LL_ADC_COMMON_INSTANCE(ADC1),
                                   LL_ADC_PATH_INTERNAL_TEMPSENSOR);

    adc_init.Clock = LL_ADC_CLOCK_SYNC_PCLK_DIV4;
    adc_init.Resolution = LL_ADC_RESOLUTION_12B;
    adc_init.DataAlignment = LL_ADC_DATA_ALIGN_RIGHT;
    adc_init.LowPowerMode = LL_ADC_LP_MODE_NONE;
    LL_ADC_Init(ADC1, &adc_init);

    LL_ADC_SetSamplingTimeCommonChannels(ADC1, LL_ADC_SAMPLINGTIME_239CYCLES_5);

    reg_init.TriggerSource = LL_ADC_REG_TRIG_SOFTWARE;
    reg_init.SequencerDiscont = LL_ADC_REG_SEQ_DISCONT_DISABLE;
    reg_init.ContinuousMode = LL_ADC_REG_CONV_SINGLE;
    reg_init.Overrun = LL_ADC_REG_OVR_DATA_OVERWRITTEN;
    LL_ADC_REG_Init(ADC1, &reg_init);
    LL_ADC_REG_SetSequencerScanDirection(ADC1, LL_ADC_REG_SEQ_SCAN_DIR_FORWARD);

    /* Internal temperature sensor stabilization. */
    delay_loop(10000u);

    LL_ADC_StartCalibration(ADC1);
    while (LL_ADC_IsCalibrationOnGoing(ADC1) != 0u && timeout-- != 0u) {
    }
    delay_loop(2000u);

    if (LL_ADC_IsEnabled(ADC1) != 0u) {
        CLEAR_BIT(ADC1->CR, ADC_CR_ADEN);
        delay_loop(1000u);
    }

    g_first_conversion = 1u;
}

void sensors_poll(sensors_state_t *state)
{
    uint16_t pa3 = 0u;
    uint16_t pa3_discard = 0u;
    uint16_t pa4 = 0u;
    uint16_t ch11 = 0u;
    int ok = 1;
    int32_t mcu_mv;
    int32_t mcu_c;
    int32_t tip_c;
    int32_t tip_x10;

    /* After 20V PWM pulses, the 8551S recovery tail can corrupt the first
       PA3 conversion even after blanking; discard it before averaging. */
    if (adc_convert(LL_ADC_CHANNEL_3, &pa3_discard, g_first_conversion) == 0) {
        ok = 0;
    }
    g_first_conversion = 0u;
    ok &= read_average(LL_ADC_CHANNEL_3, 8u, 3u, &pa3);
    ok &= read_average(LL_ADC_CHANNEL_4, 4u, 2u, &pa4);
    ok &= read_average(LL_ADC_CHANNEL_TEMPSENSOR, 4u, 2u, &ch11);

    if (ok == 0) {
        state->ok = 0u;
        state->error_count++;
        return;
    }

    state->pa3_raw = pa3;
    state->vbus_raw = pa4;
    state->mcu_raw = ch11;

    /* PA4 divider: 75k upper / 10k lower -> VBUS = raw * 3.3V/4095 * 8.5. */
    state->vbus_mv = (uint16_t)(((uint32_t)pa4 * 3300u * 85u + 20475u) / 40950u);

    /* Internal temperature: V25=0.76V, 2.5mV/C, +30 offset (reference curve). */
    mcu_mv = (int32_t)(((uint32_t)ch11 * 3300u) / 4096u);
    mcu_c = 30 + div_s32_trunc((mcu_mv - 760) * 2, 5u);
    state->mcu_c = (int16_t)mcu_c;

    if (pa3 > 3800u) {
        state->tip_open = 1u;
        state->tip_c = 0;
        state->tip_c_x10 = 0;
    } else {
        state->tip_open = 0u;
        tip_x10 = (mcu_c * 10) + (g_temp_offset_c * 10) +
                  (int32_t)(((uint32_t)tip_delta_x10_from_lut(pa3) *
                             (uint32_t)g_temp_gain_permille + 500u) / 1000u);
        if (tip_x10 >= 0) {
            tip_c = (int16_t)div_s32_trunc(tip_x10 + 5, 10u);
        } else {
            tip_c = (int16_t)div_s32_trunc(tip_x10 - 5, 10u);
        }
        state->tip_c = (int16_t)tip_c;
        state->tip_c_x10 = (int16_t)tip_x10;
    }
    state->ok = 1u;
}
