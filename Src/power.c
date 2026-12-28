#include "power.h"

#include "heater.h"

#define RES_TOP_OHM        235u   /* two 470R in parallel */
#define RES_BOT_OHM        100u
#define RES_470_OHM        470u
#define RES_470_ALLOW_UW   125000u /* 0805 rated 125mW; raised from 95.6mW per PCB+case thermal test */
#define R_COLD_TOTAL_MILLIOHM    2800u /* R_COLD_TOTAL_OHM = 2.8 (2.5R tip + 0.3R wiring) */
#define R_HOT_ALPHA_MILLI_PER_C  600u  /* R_HOT_ALPHA = 0.0006 /C */
#define POWER_AVG_SAMPLES   20u        /* 20 x 100 ms = 2 s */

static uint16_t g_duty_hist[POWER_AVG_SAMPLES];
static uint8_t g_duty_hist_idx;
static uint8_t g_duty_hist_count;
static uint32_t g_duty_hist_sum;
static uint16_t g_avg_duty_q4;
static uint16_t g_power_x10;

uint16_t power_r_total_milliohm(int16_t tip_c)
{
    int32_t dt = (int32_t)tip_c - 25;
    uint32_t r;

    if (dt < 0) {
        dt = 0;
    } else if (dt > 500) {
        dt = 500;
    }
    r = R_COLD_TOTAL_MILLIOHM +
        ((uint32_t)dt * R_COLD_TOTAL_MILLIOHM * R_HOT_ALPHA_MILLI_PER_C) / 1000000u;
    return (uint16_t)r;
}

void power_avg_reset(void)
{
    g_duty_hist_idx = 0u;
    g_duty_hist_count = 0u;
    g_duty_hist_sum = 0u;
    g_avg_duty_q4 = 0u;
    g_power_x10 = 0u;
}

void power_avg_push(uint16_t duty_q4, uint16_t vbus_mv, int16_t tip_c)
{
    uint32_t full_mw;
    uint16_t r_mohm;

    if (vbus_mv > 24000u) {
        vbus_mv = 24000u;
    }
    if (g_duty_hist_count < POWER_AVG_SAMPLES) {
        g_duty_hist[g_duty_hist_idx] = duty_q4;
        g_duty_hist_sum += duty_q4;
        g_duty_hist_count++;
    } else {
        g_duty_hist_sum -= g_duty_hist[g_duty_hist_idx];
        g_duty_hist[g_duty_hist_idx] = duty_q4;
        g_duty_hist_sum += duty_q4;
    }
    g_duty_hist_idx++;
    if (g_duty_hist_idx >= POWER_AVG_SAMPLES) {
        g_duty_hist_idx = 0u;
    }

    g_avg_duty_q4 = (uint16_t)(g_duty_hist_sum / g_duty_hist_count);
    r_mohm = power_r_total_milliohm(tip_c);
    /* full_mw: power at 100% duty in mW; avg_q4/19200 is the duty ratio. */
    full_mw = ((uint32_t)vbus_mv * vbus_mv) / r_mohm;
    g_power_x10 = (uint16_t)((full_mw * g_avg_duty_q4) / 1920000u);
}

uint16_t power_avg_duty_q4(void)
{
    return g_avg_duty_q4;
}

uint16_t power_estimate_x10(void)
{
    return g_power_x10;
}

/* Gate divider on-state power per 470R:
   P = (VBUS*235/335)^2 / 470. Average power scales with duty, so limit
   the duty (averaged over the 100ms control period, including measurement
   blanking) to keep each 470R within RES_470_ALLOW_UW (125mW, full 0805
   rating; raised from the earlier 95.6mW budget after PCB+case thermal test).
   A second cap limits P = VBUS^2/R(T) * duty <= power_limit_w. */
uint16_t power_thermal_duty_cap(uint16_t vbus_mv, int16_t tip_c)
{
    uint32_t vtop_mv = ((uint32_t)vbus_mv * RES_TOP_OHM) / (RES_TOP_OHM + RES_BOT_OHM);
    uint32_t p_on_uw;
    uint32_t cap = HEATER_PWM_PERIOD;

    if (vbus_mv == 0u) {
        return 0u;
    }
    if (vtop_mv != 0u) {
        p_on_uw = (vtop_mv * vtop_mv) / RES_470_OHM;
        if (p_on_uw != 0u) {
            cap = ((uint32_t)HEATER_PWM_PERIOD * RES_470_ALLOW_UW) / p_on_uw;
            if (cap > HEATER_PWM_PERIOD) {
                cap = HEATER_PWM_PERIOD;
            }
        }
    }
    return (uint16_t)cap;
}

uint16_t power_watt_duty_cap(uint16_t vbus_mv, int16_t tip_c, uint8_t limit_w)
{
    uint32_t full_mw;
    uint32_t cap_w;
    uint16_t r_mohm;

    if (vbus_mv == 0u) {
        return 0u;
    }
    r_mohm = power_r_total_milliohm(tip_c);
    full_mw = ((uint32_t)vbus_mv * vbus_mv) / r_mohm;
    if (full_mw == 0u) {
        return 0u;
    }
    cap_w = ((uint32_t)limit_w * 1000u * HEATER_PWM_PERIOD) / full_mw;
    if (cap_w > HEATER_PWM_PERIOD) {
        cap_w = HEATER_PWM_PERIOD;
    }
    return (uint16_t)cap_w;
}

/* Combined hard cap = min(thermal, watt). */
uint16_t power_duty_cap(uint16_t vbus_mv, int16_t tip_c, uint8_t limit_w)
{
    uint16_t thermal = power_thermal_duty_cap(vbus_mv, tip_c);
    uint16_t watt = power_watt_duty_cap(vbus_mv, tip_c, limit_w);
    return (watt < thermal) ? watt : thermal;
}

/* PID output is normalized to 5V power: out=1000 means 100% duty at 5V.
   At higher VBUS, scale PWM duty by (5V/VBUS)^2 so loop gain and power
   stay constant; max_out corresponds to the resistor-limited duty cap. */
uint16_t power_max_out(uint16_t vbus_mv, uint16_t duty_cap)
{
    uint32_t vd = ((uint32_t)vbus_mv + 50u) / 100u;
    uint32_t out_at_5v;
    uint32_t out;

    if (vd < 50u) {
        vd = 50u;
    } else if (vd > 300u) {
        vd = 300u;
    }
    out_at_5v = ((uint32_t)duty_cap * 1000u + 600u) / HEATER_PWM_PERIOD;
    out = (out_at_5v * vd * vd + 1250u) / 2500u;
    if (out > 65535u) {
        out = 65535u;
    }
    return (uint16_t)out;
}

/* Return target duty in 1/16 PWM-count units for fine resolution at 20V. */
uint16_t power_duty_q4(uint16_t out, uint16_t vbus_mv, uint16_t duty_cap)
{
    uint32_t vd = ((uint32_t)vbus_mv + 50u) / 100u;
    uint32_t max_q4 = ((uint32_t)out * HEATER_PWM_PERIOD * 16u + 500u) / 1000u;
    uint32_t cap_q4 = (uint32_t)duty_cap * 16u;
    uint32_t scaled;

    if (vd < 50u) {
        vd = 50u;
    } else if (vd > 300u) {
        vd = 300u;
    }
    scaled = ((uint32_t)out * 48000u + (vd * vd) / 2u) / (vd * vd);
    if (scaled > max_q4) {
        scaled = max_q4;
    }
    if (scaled > cap_q4) {
        scaled = cap_q4;
    }
    if (scaled > HEATER_PWM_PERIOD * 16u) {
        scaled = HEATER_PWM_PERIOD * 16u;
    }
    return (uint16_t)scaled;
}

