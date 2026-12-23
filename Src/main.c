#include "board.h"
#include "control.h"
#include "display.h"
#include "heater.h"
#include "input.h"
#include "sensors.h"
#include "settings.h"
#include "stats.h"
#include "ui_strings.h"

#include "py32f0xx.h"

#define CONTROL_PERIOD_MS  100u
#define DISPLAY_PERIOD_MS  200u
#define SETPOINT_DEFAULT_C 200
#define SETPOINT_MIN_C     50
#define SETPOINT_MAX_C     SETTINGS_MAX_SETPOINT_C
#define SETPOINT_STEP_C    5
#define HEAT_TIMEOUT_MS    600000u
#define TEMP_TRIP_C        430
#define VBUS_MIN_HEAT_MV   3500u
#define VBUS_MAX_HEAT_MV   22000u
#define KEY_LOCKOUT_MS     50u
#define MID_LONG_PRESS_MS  1000u
#define SETPOINT_SAVE_DELAY_MS 2000u
#define MENU_NONE          0u
#define MENU_IDX_OFFSET    0u
#define MENU_IDX_GAIN      1u
#define MENU_IDX_SLEEP     2u
#define MENU_IDX_STBY      3u
#define MENU_IDX_ROT       4u
#define MENU_IDX_LANG      5u
#define MENU_IDX_PID_KP    6u
#define MENU_IDX_PID_KI    7u
#define MENU_IDX_PID_KD    8u
#define MENU_IDX_POWER     9u
#define MENU_IDX_RESET     10u
#define MENU_IDX_APPLY     11u
#define MENU_ITEM_COUNT    12u
#define MENU_TIMEOUT_MS    60000u
#define STANDBY_TO_SLEEP_MS 300000u
#define DISPLAY_DIM_TIMEOUT_MS 30000u
#define DISPLAY_CONTRAST_NORMAL 0x48u
#define DISPLAY_CONTRAST_DIM    0x10u
#define ADJ_REPEAT_DELAY_MS 500u
#define ADJ_REPEAT_PERIOD_MS 120u
#define BOOST_DELTA_C      50
#define BOOST_DURATION_MS  30000u
#define BOOST_CHORD_MS     300u
#define TEMP_MIN_VALID_C   (-50)
#define TEMP_MAX_VALID_C   600
#define TEMP_MAX_STEP_X10  1000 /* 100 C per 100 ms: above real 20V ramp, catches gross glitches */
#define NOHEAT_TIMEOUT_MS  10000u
#define NOHEAT_MIN_RISE_X10 50
#define OFF_RISE_WINDOW_MS 5000u
#define OFF_RISE_LIMIT_X10 100
#define FAULT_LATCH_MS     5000u
#define STATS_FLUSH_INTERVAL_MS 300000u
#define DITHER_PERIOD_MS   10u
#define TRACE_LEN          32u
#define VBUS_REF_MV        5000u
#define RES_TOP_OHM        235u   /* two 470R in parallel */
#define RES_BOT_OHM        100u
#define RES_470_OHM        470u
#define RES_470_ALLOW_UW   ((125000u * 65u) / 85u) /* 125mW, 65C rise */
#define R_COLD_TOTAL_MILLIOHM    2800u /* R_COLD_TOTAL_OHM = 2.8 (2.5R tip + 0.3R wiring) */
#define R_HOT_ALPHA_MILLI_PER_C  600u  /* R_HOT_ALPHA = 0.0006 /C */
#define POWER_AVG_SAMPLES   20u        /* 20 x 100 ms = 2 s */

volatile uint32_t g_dbg_uptime_ms;
volatile uint16_t g_dbg_pa3_raw;
volatile uint16_t g_dbg_vbus_mv;
volatile uint16_t g_dbg_mcu_raw;
volatile uint8_t g_dbg_display_ok;
volatile uint8_t g_dbg_sensor_ok;
volatile uint8_t g_dbg_keys;
volatile uint8_t g_dbg_u10_level;
volatile uint32_t g_dbg_u10_events;
volatile uint16_t g_dbg_heater_duty;
volatile uint8_t g_dbg_heater_on;
volatile uint8_t g_dbg_heat_request;
volatile uint8_t g_dbg_sleep_active;
volatile uint32_t g_dbg_heat_blocks;
volatile uint32_t g_dbg_heat_trips;
volatile int16_t g_dbg_tip_c;
volatile int16_t g_dbg_tip_c_x10;
volatile int16_t g_dbg_setpoint_c;
volatile uint16_t g_dbg_pid_out;
volatile int32_t g_dbg_pid_i;
volatile uint16_t g_dbg_poll_ms;
volatile uint16_t g_dbg_duty_cap;
volatile uint16_t g_dbg_max_out;
volatile uint16_t g_dbg_duty_target;
volatile uint16_t g_dbg_duty_q4;
volatile int16_t g_dbg_temp_offset_c;
volatile int16_t g_dbg_temp_gain_permille;
volatile uint8_t g_dbg_menu_mode;
volatile uint8_t g_dbg_settings_save_ok;
volatile uint32_t g_dbg_settings_saves;
volatile uint32_t g_dbg_settings_resets;
volatile uint16_t g_dbg_sleep_timeout_s;
volatile uint8_t g_dbg_left_hand;
volatile uint8_t g_dbg_power_limit_w;
volatile int16_t g_dbg_standby_temp_c;
volatile uint8_t g_dbg_language;
volatile uint16_t g_dbg_pid_kp;
volatile uint16_t g_dbg_pid_ki;
volatile uint16_t g_dbg_pid_kd;
volatile uint8_t g_dbg_standby_active;
volatile uint8_t g_dbg_boost_active;
volatile uint8_t g_dbg_fault_code;
volatile uint8_t g_dbg_display_dimmed;
volatile uint16_t g_dbg_avg_duty_q4;
volatile uint16_t g_dbg_power_x10;
volatile uint16_t g_dbg_r_total_mohm;
volatile uint8_t g_trace_idx;
volatile uint8_t g_trace_count;
volatile int16_t g_trace_temp_x10[TRACE_LEN];
volatile uint16_t g_trace_out[TRACE_LEN];
volatile uint16_t g_trace_duty[TRACE_LEN];
volatile int16_t g_trace_i[TRACE_LEN];

static input_state_t g_input;
static sensors_state_t g_sensors;
static control_t g_control;
static settings_values_t g_cfg;
static int16_t g_setpoint_c = SETPOINT_DEFAULT_C;
static uint8_t g_heat_request;
static uint32_t g_heat_start_ms;
static uint32_t g_last_key_ms;
static uint8_t g_prev_left;
static uint8_t g_prev_right;
static uint8_t g_menu_mode;
static settings_values_t g_edit;
static uint8_t g_apply_yes;
static uint8_t g_reset_yes;
static uint8_t g_mid_down;
static uint8_t g_mid_long_sent;
static uint32_t g_mid_down_ms;
static uint8_t g_setpoint_dirty;
static uint32_t g_setpoint_dirty_ms;
static uint8_t g_sleep_active;
static uint32_t g_last_activity_ms;
static uint32_t g_u10_seen_events;
static uint32_t g_duty_target_q4;
static uint32_t g_duty_acc_q4;
static uint16_t g_duty_cap_active;
static uint8_t g_trace_decim;
static uint16_t g_duty_hist[POWER_AVG_SAMPLES];
static uint8_t g_duty_hist_idx;
static uint8_t g_duty_hist_count;
static uint32_t g_duty_hist_sum;
static uint16_t g_avg_duty_q4;
static uint16_t g_power_x10;
static uint8_t g_standby_active;
static uint32_t g_standby_since_ms;
static uint32_t g_menu_key_ms;
static uint32_t g_last_ui_ms;
static uint8_t g_display_dimmed;
static uint8_t g_adj_dir;
static uint32_t g_adj_next_ms;
static uint8_t g_boost_active;
static uint32_t g_boost_until_ms;
static uint8_t g_boost_chord_active;
static uint32_t g_boost_chord_ms;
static uint8_t g_boost_chord_fired;
static uint8_t g_fault_latch_code;
static uint32_t g_fault_latch_ms;
static uint8_t g_fault_block;
static int16_t g_prev_tip_x10;
static uint8_t g_prev_tip_valid;
static uint32_t g_noheat_ms;
static int16_t g_noheat_base_x10;
static uint32_t g_off_rise_start_ms;
static int16_t g_off_rise_base_x10;
static uint8_t g_off_rise_valid;
static uint8_t g_prev_sensor_ok;
static uint32_t g_stats_flush_ms;

static char *append_char(char *p, char c)
{
    *p++ = c;
    return p;
}

static char *append_text(char *p, const char *text)
{
    while (*text != '\0') {
        *p++ = *text++;
    }
    return p;
}

static char *append_uint(char *p, uint32_t value, int min_width, char pad)
{
    char tmp[10];
    int n = 0;

    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u);
    while (n < min_width) {
        tmp[n++] = pad;
    }
    while (n > 0) {
        *p++ = tmp[--n];
    }
    return p;
}

static uint8_t persistent_fault_code(void)
{
    if (g_sensors.ok == 0u) {
        return FAULT_SEN;
    }
    if (g_sensors.tip_open != 0u) {
        return FAULT_OPN;
    }
    if (g_sensors.vbus_mv > VBUS_MAX_HEAT_MV) {
        return FAULT_OVP;
    }
    if (g_sensors.vbus_mv < VBUS_MIN_HEAT_MV) {
        return FAULT_LOV;
    }
    return FAULT_NONE;
}

static uint8_t active_fault_code(uint32_t now)
{
    uint8_t code = persistent_fault_code();

    if (code != FAULT_NONE) {
        return code;
    }
    if ((g_fault_latch_code != FAULT_NONE) &&
        ((uint32_t)(now - g_fault_latch_ms) < FAULT_LATCH_MS)) {
        return g_fault_latch_code;
    }
    return FAULT_NONE;
}

static const char *fault_code_text(uint8_t code)
{
    switch (code) {
    case FAULT_SEN: return "SEN";
    case FAULT_OPN: return "OPN";
    case FAULT_OVP: return "OVP";
    case FAULT_LOV: return "LOV";
    case FAULT_HOT: return "HOT";
    case FAULT_TIM: return "TIM";
    case FAULT_NOH: return "NOH";
    case FAULT_STK: return "STK";
    default: return "";
    }
}

static void latch_fault(uint8_t code, uint32_t now)
{
    g_fault_latch_code = code;
    g_fault_latch_ms = now;
    stats_add_fault(code);
    stats_flush();
}

static void note_activity(uint32_t now)
{
    g_last_activity_ms = now;
    g_last_ui_ms = now;
    if ((g_standby_active != 0u) && (g_heat_request != 0u)) {
        g_standby_active = 0u;
    }
}

static uint16_t r_total_milliohm(int16_t tip_c)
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

static void power_average_reset(void)
{
    g_duty_hist_idx = 0u;
    g_duty_hist_count = 0u;
    g_duty_hist_sum = 0u;
    g_avg_duty_q4 = 0u;
    g_power_x10 = 0u;
}

static void power_average_push(uint16_t duty_q4, uint16_t vbus_mv, int16_t tip_c)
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
    r_mohm = r_total_milliohm(tip_c);
    /* full_mw: power at 100% duty in mW; avg_q4/19200 is the duty ratio. */
    full_mw = ((uint32_t)vbus_mv * vbus_mv) / r_mohm;
    g_power_x10 = (uint16_t)((full_mw * g_avg_duty_q4) / 1920000u);
}

static int can_heat(void)
{
    return (g_sensors.ok != 0u) && (g_sensors.tip_open == 0u) &&
           (g_sensors.vbus_mv >= VBUS_MIN_HEAT_MV) &&
           (g_sensors.vbus_mv <= VBUS_MAX_HEAT_MV) &&
           (g_fault_block == 0u);
}

/* Linear interpolation: 2ms at 5V, 20ms at 20V. */
static uint32_t blanking_us_from_vbus(uint16_t vbus_mv)
{
    if (vbus_mv <= HEATER_BLANKING_MIN_MV) {
        return HEATER_BLANKING_MIN_US;
    }
    if (vbus_mv >= HEATER_BLANKING_MAX_MV) {
        return HEATER_BLANKING_MAX_US;
    }
    return HEATER_BLANKING_MIN_US +
           (((uint32_t)(vbus_mv - HEATER_BLANKING_MIN_MV) * 6u) / 5u);
}

/* Gate divider on-state power per 470R:
   P = (VBUS*235/335)^2 / 470. Average power scales with duty, so limit
   duty to keep each 470R within 125mW * (65C/85C) ~= 95.6mW average. */
static uint16_t duty_cap_from_resistor(uint16_t vbus_mv)
{
    uint32_t vtop_mv = ((uint32_t)vbus_mv * RES_TOP_OHM) / (RES_TOP_OHM + RES_BOT_OHM);
    uint32_t p_on_uw;
    uint32_t cap = HEATER_PWM_PERIOD;
    uint32_t full_mw;
    uint32_t cap_w;
    uint16_t r_mohm;

    if (vtop_mv != 0u) {
        p_on_uw = (vtop_mv * vtop_mv) / RES_470_OHM;
        if (p_on_uw != 0u) {
            cap = ((uint32_t)HEATER_PWM_PERIOD * RES_470_ALLOW_UW) / p_on_uw;
            if (cap > HEATER_PWM_PERIOD) {
                cap = HEATER_PWM_PERIOD;
            }
        }
    }

    if (vbus_mv == 0u) {
        return 0u;
    }
    r_mohm = r_total_milliohm(g_sensors.tip_c);
    full_mw = ((uint32_t)vbus_mv * vbus_mv) / r_mohm;
    if (full_mw == 0u) {
        return 0u;
    }
    /* Watt limit: duty such that P = VBUS^2/R(T) * duty <= power_limit_w. */
    cap_w = ((uint32_t)g_cfg.power_limit_w * 1000u * HEATER_PWM_PERIOD) / full_mw;
    if (cap_w < cap) {
        cap = cap_w;
    }
    if (cap > HEATER_PWM_PERIOD) {
        cap = HEATER_PWM_PERIOD;
    }
    return (uint16_t)cap;
}

/* PID output is normalized to 5V power: out=1000 means 100% duty at 5V.
   At higher VBUS, scale PWM duty by (5V/VBUS)^2 so loop gain and power
   stay constant; max_out corresponds to the resistor-limited duty cap. */
static uint16_t max_power_output(uint16_t vbus_mv, uint16_t duty_cap)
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
static uint16_t duty_q4_from_power_output(uint16_t out, uint16_t vbus_mv,
                                          uint16_t duty_cap)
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

static void apply_dither_slice(void)
{
    uint32_t acc = g_duty_acc_q4 + g_duty_target_q4;
    uint32_t duty = acc >> 4;

    g_duty_acc_q4 = acc & 0x0Fu;
    if (duty > g_duty_cap_active) {
        duty = g_duty_cap_active;
        g_duty_acc_q4 = 0;
    }
    if (duty > HEATER_PWM_PERIOD) {
        duty = HEATER_PWM_PERIOD;
    }
    heater_set_duty((uint16_t)duty);
}

static void update_debug(void)
{
    g_dbg_uptime_ms = board_uptime_ms();
    g_dbg_pa3_raw = g_sensors.pa3_raw;
    g_dbg_vbus_mv = g_sensors.vbus_mv;
    g_dbg_mcu_raw = g_sensors.mcu_raw;
    g_dbg_sensor_ok = g_sensors.ok;
    g_dbg_keys = (uint8_t)((g_input.left << 0) | (g_input.mid << 1) |
                           (g_input.right << 2));
    g_dbg_u10_level = g_input.u10_level;
    g_dbg_u10_events = g_input.u10_low_events;
    g_dbg_heater_duty = heater_get_duty();
    g_dbg_heater_on = heater_is_enabled();
    g_dbg_heat_request = g_heat_request;
    g_dbg_sleep_active = g_sleep_active;
    g_dbg_tip_c = g_sensors.tip_c;
    g_dbg_tip_c_x10 = g_sensors.tip_c_x10;
    g_dbg_setpoint_c = g_setpoint_c;
    g_dbg_pid_out = (uint16_t)g_control.last_out;
    g_dbg_pid_i = g_control.last_i;
    g_dbg_temp_offset_c = g_cfg.temp_offset_c;
    g_dbg_temp_gain_permille = g_cfg.temp_gain_permille;
    g_dbg_menu_mode = g_menu_mode;
    g_dbg_sleep_timeout_s = g_cfg.sleep_timeout_s;
    g_dbg_left_hand = g_cfg.display_flip;
    g_dbg_power_limit_w = g_cfg.power_limit_w;
    g_dbg_standby_temp_c = g_cfg.standby_temp_c;
    g_dbg_language = g_cfg.language;
    g_dbg_pid_kp = g_cfg.pid_kp;
    g_dbg_pid_ki = g_cfg.pid_ki;
    g_dbg_pid_kd = g_cfg.pid_kd;
    g_dbg_standby_active = g_standby_active;
    g_dbg_boost_active = g_boost_active;
    g_dbg_fault_code = active_fault_code(board_uptime_ms());
    g_dbg_display_dimmed = g_display_dimmed;
    g_dbg_avg_duty_q4 = g_avg_duty_q4;
    g_dbg_power_x10 = g_power_x10;
    g_dbg_r_total_mohm = r_total_milliohm(g_sensors.tip_c);
}

static void format_menu_value(uint8_t idx, char *out)
{
    char *v = out;
    uint8_t lang = (g_cfg.language != 0u) ? 1u : 0u;

    if (idx == MENU_IDX_OFFSET) {
        if (g_edit.temp_offset_c < 0) {
            v = append_char(v, '-');
            v = append_uint(v, (uint32_t)(-g_edit.temp_offset_c), 2, '0');
        } else {
            v = append_char(v, '+');
            v = append_uint(v, (uint32_t)g_edit.temp_offset_c, 2, '0');
        }
        v = append_char(v, 'C');
    } else if (idx == MENU_IDX_GAIN) {
        v = append_uint(v, ((uint32_t)g_edit.temp_gain_permille + 5u) / 10u, 1, ' ');
        v = append_char(v, '%');
    } else if (idx == MENU_IDX_SLEEP) {
        v = append_uint(v, (uint32_t)g_edit.sleep_timeout_s, 1, ' ');
        v = append_char(v, 'S');
    } else if (idx == MENU_IDX_STBY) {
        v = append_uint(v, (uint32_t)g_edit.standby_temp_c, 1, ' ');
        v = append_char(v, 'C');
    } else if (idx == MENU_IDX_ROT) {
        v = append_text(v, (g_edit.display_flip != 0u) ? k_ui_val_left_hand[lang]
                                                         : k_ui_val_right_hand[lang]);
    } else if (idx == MENU_IDX_LANG) {
        v = append_text(v, k_ui_lang_values[(g_edit.language != 0u) ? 1u : 0u]);
    } else if (idx == MENU_IDX_PID_KP) {
        v = append_uint(v, (uint32_t)g_edit.pid_kp, 1, ' ');
    } else if (idx == MENU_IDX_PID_KI) {
        v = append_uint(v, (uint32_t)g_edit.pid_ki, 1, ' ');
    } else if (idx == MENU_IDX_PID_KD) {
        v = append_uint(v, (uint32_t)g_edit.pid_kd, 1, ' ');
    } else if (idx == MENU_IDX_POWER) {
        v = append_uint(v, (uint32_t)g_edit.power_limit_w, 1, ' ');
        v = append_char(v, 'W');
    } else if (idx == MENU_IDX_RESET) {
        v = append_text(v, (g_reset_yes != 0u) ? k_ui_val_yes[lang] : k_ui_val_no[lang]);
    } else {
        v = append_text(v, (g_apply_yes != 0u) ? k_ui_val_yes[lang] : k_ui_val_no[lang]);
    }
    *v = '\0';
}

static void render_screen(void)
{
    char big[4];
    char line[8];
    char *p;

    display_clear();

    if (g_menu_mode != MENU_NONE) {
        uint8_t idx = (uint8_t)(g_menu_mode - 1u);
        uint8_t page_start = (uint8_t)((idx / 3u) * 3u);
        uint8_t row;
        uint8_t lang = (g_cfg.language != 0u) ? 1u : 0u;
        char mval[16];

        for (row = 0u; row < 3u; row++) {
            uint8_t item = (uint8_t)(page_start + row);
            int16_t vw;
            int vx;
            int y = (int)(row * 10u);
            if (item >= MENU_ITEM_COUNT) {
                break;
            }
            format_menu_value(item, mval);
            vw = display_ui_text_width(mval);
            vx = 96 - (int)vw;
            display_draw_ui_text(0, y, (item == idx) ? ">" : " ");
            display_draw_ui_text(8, y, k_ui_menu_names[lang][item]);
            display_draw_ui_text(vx, y, mval);
        }
        return;
    }

    {
        uint32_t rnow = board_uptime_ms();
        uint8_t fcode = active_fault_code(rnow);
        if (fcode != FAULT_NONE) {
            const char *ft = fault_code_text(fcode);
            big[0] = ft[0];
            big[1] = ft[1];
            big[2] = ft[2];
            big[3] = '\0';
        } else if (g_sensors.tip_open != 0u) {
            big[0] = 'O';
            big[1] = 'P';
            big[2] = 'N';
            big[3] = '\0';
        } else if (g_sensors.tip_c < 0) {
            int32_t mag = -(int32_t)g_sensors.tip_c;
            if (mag > 99) {
                mag = 99;
            }
            p = big;
            p = append_char(p, '-');
            p = append_uint(p, (uint32_t)mag, 2, ' ');
            *p = '\0';
        } else if (g_sensors.tip_c > 999) {
            big[0] = '9';
            big[1] = '9';
            big[2] = '9';
            big[3] = '\0';
        } else {
            p = big;
            p = append_uint(p, (uint32_t)g_sensors.tip_c, 3, ' ');
            *p = '\0';
        }
    }
    display_draw_text_x3(0, 1, big);

    p = line;
    {
        uint16_t shown_sp = (uint16_t)g_setpoint_c;
        if (g_heat_request != 0u) {
            if (g_standby_active != 0u) {
                p = append_text(p, "SBY");
                shown_sp = (uint16_t)g_cfg.standby_temp_c;
            } else if (g_boost_active != 0u) {
                int32_t boosted = (int32_t)g_setpoint_c + BOOST_DELTA_C;
                if (boosted > SETPOINT_MAX_C) {
                    boosted = SETPOINT_MAX_C;
                }
                p = append_text(p, "BST");
                shown_sp = (uint16_t)boosted;
            } else {
                p = append_text(p, "ON ");
            }
        } else if (g_sleep_active != 0u) {
            p = append_text(p, "SLP");
        } else {
            p = append_text(p, "OFF");
        }
        p = append_uint(p, (uint32_t)shown_sp, 3, ' ');
        *p = '\0';
    }
    display_draw_text(58, 0, line);

    p = line;
    p = append_char(p, 'V');
    p = append_uint(p, (uint32_t)g_sensors.vbus_mv / 1000u, 1, ' ');
    p = append_char(p, '.');
    p = append_uint(p, ((uint32_t)g_sensors.vbus_mv % 1000u) / 10u, 2, '0');
    *p = '\0';
    display_draw_text(58, 8, line);

    p = line;
    p = append_char(p, 'D');
    p = append_uint(p, ((uint32_t)g_avg_duty_q4 * 100u + 9600u) / 19200u, 2, '0');
    p = append_char(p, '%');
    *p = '\0';
    display_draw_text(58, 16, line);

    p = line;
    p = append_char(p, 'P');
    {
        uint32_t power = g_power_x10;
        if (power > 999u) {
            power = 999u;
        }
        p = append_uint(p, power / 10u, 2, ' ');
        p = append_char(p, '.');
        p = append_char(p, (char)('0' + (power % 10u)));
    }
    p = append_char(p, 'W');
    *p = '\0';
    display_draw_text(58, 24, line);
}

static void trace_reset(void);

static void clear_heater_output(void)
{
    heater_disable();
    control_reset(&g_control);
    g_duty_target_q4 = 0u;
    g_duty_acc_q4 = 0u;
    g_dbg_duty_target = 0u;
    g_dbg_duty_q4 = 0u;
    g_boost_active = 0u;
    g_noheat_ms = 0u;
    g_prev_tip_valid = 0u;
    g_off_rise_valid = 0u;
    power_average_reset();
}

static void stop_heating(void)
{
    g_heat_request = 0u;
    g_sleep_active = 0u;
    g_standby_active = 0u;
    clear_heater_output();
    stats_flush();
}

static void enter_sleep(void)
{
    g_heat_request = 0u;
    g_sleep_active = 1u;
    g_standby_active = 0u;
    clear_heater_output();
    stats_flush();
}

static void start_heating(uint32_t now)
{
    if (can_heat() == 0) {
        uint8_t code = persistent_fault_code();
        if (code == FAULT_NONE) {
            code = (g_fault_block != 0u) ? FAULT_STK : FAULT_SEN;
        }
        stats_add_fault(code);
        g_fault_latch_code = code;
        g_fault_latch_ms = now;
        g_dbg_heat_blocks++;
        return;
    }
    g_heat_request = 1u;
    g_sleep_active = 0u;
    g_standby_active = 0u;
    g_boost_active = 0u;
    g_heat_start_ms = now;
    g_last_activity_ms = now;
    g_last_ui_ms = now;
    g_stats_flush_ms = 0u;
    clear_heater_output();
    trace_reset();
}

static void trace_reset(void)
{
    g_trace_idx = 0u;
    g_trace_count = 0u;
    g_trace_decim = 0u;
}

static const uint16_t k_sleep_options[] = {30u, 60u, 120u, 300u};
static const uint16_t k_standby_options[] = {100u, 150u, 200u};

static uint8_t sleep_option_index(uint16_t value)
{
    uint8_t i;

    for (i = 0u; i < 4u; i++) {
        if (k_sleep_options[i] == value) {
            return i;
        }
    }
    return 1u;
}

static uint8_t standby_option_index(int16_t value)
{
    uint8_t i;

    for (i = 0u; i < 3u; i++) {
        if (k_standby_options[i] == (uint16_t)value) {
            return i;
        }
    }
    return 1u;
}

static void apply_settings(void)
{
    g_setpoint_c = g_cfg.setpoint_c;
    sensors_set_calibration(g_cfg.temp_offset_c, g_cfg.temp_gain_permille);
    input_set_swap_left_right(g_cfg.display_flip);
    display_set_orientation(g_cfg.display_flip);
    control_set_gains(g_cfg.pid_kp, g_cfg.pid_ki, g_cfg.pid_kd);
}

static void save_settings(void)
{
    board_watchdog_feed();
    g_dbg_settings_save_ok = (uint8_t)(settings_save(&g_cfg) ? 1u : 0u);
    if (g_dbg_settings_save_ok != 0u) {
        g_dbg_settings_saves++;
        g_setpoint_dirty = 0u;
    }
}

static void menu_apply_and_exit(uint32_t now)
{
    g_cfg = g_edit;
    apply_settings();
    control_reset(&g_control);
    g_menu_mode = MENU_NONE;
    save_settings();
    if (g_dbg_settings_save_ok == 0u) {
        g_setpoint_dirty = 1u;
        g_setpoint_dirty_ms = now;
    }
}

static void handle_mid_long(uint32_t now)
{
    if (g_menu_mode == MENU_NONE) {
        stop_heating();
        g_edit = g_cfg;
        g_apply_yes = 1u;
        g_reset_yes = 0u;
        g_menu_mode = (uint8_t)(MENU_IDX_OFFSET + 1u);
        g_menu_key_ms = now;
        g_fault_latch_code = FAULT_NONE;
        g_fault_block = 0u;
        g_display_dimmed = 0u;
        display_set_contrast(DISPLAY_CONTRAST_NORMAL);
        note_activity(now);
    } else {
        g_menu_key_ms = now;
        g_fault_latch_code = FAULT_NONE;
        g_fault_block = 0u;
        menu_apply_and_exit(now);
    }
}

static void handle_mid_short(uint32_t now)
{
    if (g_menu_mode != MENU_NONE) {
        uint8_t idx = (uint8_t)(g_menu_mode - 1u);

        g_menu_key_ms = now;
        g_fault_latch_code = FAULT_NONE;
        if (idx == MENU_IDX_APPLY) {
            if (g_apply_yes != 0u) {
                menu_apply_and_exit(now);
            } else {
                g_menu_mode = MENU_NONE;
            }
        } else if (idx == MENU_IDX_RESET) {
            if (g_reset_yes != 0u) {
                settings_defaults(&g_cfg);
                apply_settings();
                control_reset(&g_control);
                g_dbg_settings_resets++;
                g_menu_mode = MENU_NONE;
                save_settings();
                if (g_dbg_settings_save_ok == 0u) {
                    g_setpoint_dirty = 1u;
                    g_setpoint_dirty_ms = now;
                }
            } else {
                g_menu_mode++;
            }
            g_reset_yes = 0u;
        } else {
            g_menu_mode++;
        }
    } else if (g_sleep_active != 0u) {
        g_fault_latch_code = FAULT_NONE;
        g_fault_block = 0u;
        start_heating(now);
    } else if (g_heat_request != 0u) {
        g_fault_latch_code = FAULT_NONE;
        stop_heating();
    } else {
        g_fault_latch_code = FAULT_NONE;
        g_fault_block = 0u;
        start_heating(now);
    }
}

static uint8_t adjust_is_repeatable(void)
{
    if (g_menu_mode == MENU_NONE) {
        return 1u;
    }
    {
        uint8_t idx = (uint8_t)(g_menu_mode - 1u);
        return (uint8_t)((idx == MENU_IDX_OFFSET) || (idx == MENU_IDX_GAIN) ||
                         (idx == MENU_IDX_POWER) || (idx == MENU_IDX_PID_KP) ||
                         (idx == MENU_IDX_PID_KI) || (idx == MENU_IDX_PID_KD));
    }
}

static void adjust_step(uint8_t dir, uint32_t now)
{
    uint8_t left = (dir == 1u) ? 1u : 0u;
    uint8_t right = (dir == 2u) ? 1u : 0u;

    if (g_menu_mode != MENU_NONE) {
        uint8_t idx = (uint8_t)(g_menu_mode - 1u);
        if (idx == MENU_IDX_OFFSET) {
            if ((left != 0u) && (g_edit.temp_offset_c > SETTINGS_MIN_OFFSET_C)) {
                g_edit.temp_offset_c--;
            }
            if ((right != 0u) && (g_edit.temp_offset_c < SETTINGS_MAX_OFFSET_C)) {
                g_edit.temp_offset_c++;
            }
        } else if (idx == MENU_IDX_GAIN) {
            if ((left != 0u) && (g_edit.temp_gain_permille > SETTINGS_MIN_GAIN_PERMILLE)) {
                g_edit.temp_gain_permille = (int16_t)(g_edit.temp_gain_permille - 10);
            }
            if ((right != 0u) && (g_edit.temp_gain_permille < SETTINGS_MAX_GAIN_PERMILLE)) {
                g_edit.temp_gain_permille = (int16_t)(g_edit.temp_gain_permille + 10);
            }
        } else if (idx == MENU_IDX_SLEEP) {
            uint8_t s = sleep_option_index(g_edit.sleep_timeout_s);
            if (left != 0u) {
                s = (uint8_t)((s == 0u) ? 3u : (s - 1u));
            } else {
                s = (uint8_t)((s == 3u) ? 0u : (s + 1u));
            }
            g_edit.sleep_timeout_s = k_sleep_options[s];
        } else if (idx == MENU_IDX_STBY) {
            uint8_t s = standby_option_index(g_edit.standby_temp_c);
            if (left != 0u) {
                s = (uint8_t)((s == 0u) ? 2u : (s - 1u));
            } else {
                s = (uint8_t)((s == 2u) ? 0u : (s + 1u));
            }
            g_edit.standby_temp_c = (int16_t)k_standby_options[s];
        } else if (idx == MENU_IDX_ROT) {
            g_edit.display_flip = (left != 0u) ? 0u : 1u;
        } else if (idx == MENU_IDX_LANG) {
            g_edit.language = (right != 0u) ? 1u : 0u;
        } else if (idx == MENU_IDX_PID_KP) {
            if ((left != 0u) && (g_edit.pid_kp > SETTINGS_MIN_PID_KP)) {
                g_edit.pid_kp--;
            }
            if ((right != 0u) && (g_edit.pid_kp < SETTINGS_MAX_PID_KP)) {
                g_edit.pid_kp++;
            }
        } else if (idx == MENU_IDX_PID_KI) {
            if ((left != 0u) && ((int32_t)g_edit.pid_ki - 5 >= SETTINGS_MIN_PID_KI)) {
                g_edit.pid_ki = (uint16_t)(g_edit.pid_ki - 5u);
            }
            if ((right != 0u) && ((int32_t)g_edit.pid_ki + 5 <= SETTINGS_MAX_PID_KI)) {
                g_edit.pid_ki = (uint16_t)(g_edit.pid_ki + 5u);
            }
        } else if (idx == MENU_IDX_PID_KD) {
            if ((left != 0u) && ((int32_t)g_edit.pid_kd - 5 >= SETTINGS_MIN_PID_KD)) {
                g_edit.pid_kd = (uint16_t)(g_edit.pid_kd - 5u);
            }
            if ((right != 0u) && ((int32_t)g_edit.pid_kd + 5 <= SETTINGS_MAX_PID_KD)) {
                g_edit.pid_kd = (uint16_t)(g_edit.pid_kd + 5u);
            }
        } else if (idx == MENU_IDX_POWER) {
            if ((left != 0u) &&
                ((int32_t)g_edit.power_limit_w - 5 >= SETTINGS_MIN_POWER_LIMIT_W)) {
                g_edit.power_limit_w = (uint8_t)(g_edit.power_limit_w - 5u);
            }
            if ((right != 0u) &&
                ((int32_t)g_edit.power_limit_w + 5 <= SETTINGS_MAX_POWER_LIMIT_W)) {
                g_edit.power_limit_w = (uint8_t)(g_edit.power_limit_w + 5u);
            }
        } else if (idx == MENU_IDX_RESET) {
            g_reset_yes = (right != 0u) ? 1u : 0u;
        } else if (idx == MENU_IDX_APPLY) {
            g_apply_yes = (right != 0u) ? 1u : 0u;
        }
    } else {
        if (left != 0u) {
            if ((int32_t)g_setpoint_c - SETPOINT_STEP_C >= SETPOINT_MIN_C) {
                g_setpoint_c = (int16_t)(g_setpoint_c - SETPOINT_STEP_C);
            } else {
                g_setpoint_c = SETPOINT_MIN_C;
            }
            control_reset(&g_control);
        }
        if (right != 0u) {
            if ((int32_t)g_setpoint_c + SETPOINT_STEP_C <= SETPOINT_MAX_C) {
                g_setpoint_c = (int16_t)(g_setpoint_c + SETPOINT_STEP_C);
            }
            control_reset(&g_control);
        }
        g_cfg.setpoint_c = g_setpoint_c;
        g_setpoint_dirty = 1u;
        g_setpoint_dirty_ms = now;
    }
}

static void handle_keys(uint32_t now)
{
    uint8_t key_ok = (uint8_t)(((uint32_t)(now - g_last_key_ms) >= KEY_LOCKOUT_MS) ? 1u : 0u);

    if (g_input.mid != 0u) {
        if (g_mid_down == 0u) {
            g_mid_down = 1u;
            g_mid_down_ms = now;
            g_mid_long_sent = 0u;
        } else if ((g_mid_long_sent == 0u) &&
                   ((uint32_t)(now - g_mid_down_ms) >= MID_LONG_PRESS_MS)) {
            g_mid_long_sent = 1u;
            handle_mid_long(now);
            g_last_key_ms = now;
            note_activity(now);
            key_ok = 0u;
        }
    } else if (g_mid_down != 0u) {
        uint8_t was_long = g_mid_long_sent;
        uint32_t held_ms = (uint32_t)(now - g_mid_down_ms);
        g_mid_down = 0u;
        g_mid_long_sent = 0u;
        if ((was_long == 0u) && (held_ms >= 30u) && (key_ok != 0u)) {
            handle_mid_short(now);
            g_last_key_ms = now;
            note_activity(now);
            key_ok = 0u;
        }
    }

    if (key_ok != 0u) {
        uint8_t left_edge = ((g_input.left != 0u) && (g_prev_left == 0u)) ? 1u : 0u;
        uint8_t right_edge = ((g_input.right != 0u) && (g_prev_right == 0u)) ? 1u : 0u;

        if ((left_edge != 0u) || (right_edge != 0u)) {
            g_last_key_ms = now;
            note_activity(now);
            g_fault_latch_code = FAULT_NONE;
            g_fault_block = 0u;

            if (g_menu_mode != MENU_NONE) {
                g_menu_key_ms = now;
            } else if (g_sleep_active != 0u) {
                start_heating(now);
            }

            /* Suppress the single-step adjust when both side keys are held
               together (boost chord). */
            if ((g_input.left == 0u) || (g_input.right == 0u)) {
                uint8_t dir = (left_edge != 0u) ? 1u : 2u;
                adjust_step(dir, now);
                g_adj_dir = dir;
                g_adj_next_ms = now + ADJ_REPEAT_DELAY_MS;
            }
        } else if ((g_input.left == 0u) && (g_input.right == 0u)) {
            g_adj_dir = 0u;
        } else if (g_adj_dir != 0u) {
            uint8_t dir = ((g_input.left != 0u) && (g_input.right == 0u)) ? 1u :
                          (((g_input.right != 0u) && (g_input.left == 0u)) ? 2u : 0u);
            if ((dir != 0u) && (dir == g_adj_dir) &&
                (adjust_is_repeatable() != 0u) &&
                ((int32_t)(now - g_adj_next_ms) >= 0)) {
                adjust_step(dir, now);
                g_adj_next_ms = now + ADJ_REPEAT_PERIOD_MS;
                g_last_ui_ms = now;
                if (g_menu_mode != MENU_NONE) {
                    g_menu_key_ms = now;
                }
            }
        }
    } else if ((g_input.left == 0u) && (g_input.right == 0u)) {
        g_adj_dir = 0u;
    }

    g_prev_left = g_input.left;
    g_prev_right = g_input.right;
}

int main(void)
{
    uint32_t now;
    uint32_t next_control;
    uint32_t next_display;
    uint32_t next_dither;

    board_init();
    board_watchdog_init();
    stats_init();
    input_init();
    sensors_init();
    heater_init();
    control_reset(&g_control);

    (void)display_init();
    g_dbg_display_ok = display_is_ok();

    settings_load(&g_cfg);
    apply_settings();

    input_poll(&g_input);
    g_prev_left = g_input.left;
    g_prev_right = g_input.right;

    sensors_poll(&g_sensors);
    render_screen();
    (void)display_flush();
    update_debug();

    now = board_uptime_ms();
    next_control = now + CONTROL_PERIOD_MS;
    next_display = now + DISPLAY_PERIOD_MS;
    next_dither = now + DITHER_PERIOD_MS;

    for (;;) {
        __WFI();
        board_watchdog_feed();
        input_poll(&g_input);
        now = board_uptime_ms();
        handle_keys(now);

        if (g_input.u10_low_events != g_u10_seen_events) {
            g_u10_seen_events = g_input.u10_low_events;
            if (g_heat_request != 0u) {
                note_activity(now);
            } else if (g_sleep_active != 0u) {
                start_heating(now);
            } else {
                g_last_ui_ms = now;
            }
        }

        /* Boost chord: both side keys held together >= 300 ms toggles boost. */
        if ((g_input.left != 0u) && (g_input.right != 0u) &&
            (g_menu_mode == MENU_NONE)) {
            if (g_boost_chord_active == 0u) {
                g_boost_chord_active = 1u;
                g_boost_chord_ms = now;
                g_boost_chord_fired = 0u;
            } else if ((g_boost_chord_fired == 0u) &&
                       ((uint32_t)(now - g_boost_chord_ms) >= BOOST_CHORD_MS)) {
                g_boost_chord_fired = 1u;
                if (g_heat_request != 0u) {
                    if (g_boost_active != 0u) {
                        g_boost_active = 0u;
                    } else {
                        g_boost_active = 1u;
                        g_boost_until_ms = now + BOOST_DURATION_MS;
                        g_standby_active = 0u;
                        g_last_activity_ms = now;
                    }
                    g_last_ui_ms = now;
                }
            }
        } else {
            g_boost_chord_active = 0u;
            g_boost_chord_fired = 0u;
        }
        if ((g_boost_active != 0u) && ((int32_t)(now - g_boost_until_ms) >= 0)) {
            g_boost_active = 0u;
        }

        if (g_menu_mode != MENU_NONE) {
            if ((uint32_t)(now - g_menu_key_ms) >= MENU_TIMEOUT_MS) {
                g_menu_mode = MENU_NONE;
            }
        } else if (g_heat_request != 0u) {
            if (g_standby_active == 0u) {
                if ((uint32_t)(now - g_last_activity_ms) >=
                    (uint32_t)g_cfg.sleep_timeout_s * 1000u) {
                    g_standby_active = 1u;
                    g_standby_since_ms = now;
                    g_boost_active = 0u;
                }
            } else if ((uint32_t)(now - g_standby_since_ms) >= STANDBY_TO_SLEEP_MS) {
                enter_sleep();
            }
        }

        if ((g_heat_request != 0u) &&
            ((uint32_t)(now - g_heat_start_ms) >= HEAT_TIMEOUT_MS)) {
            latch_fault(FAULT_TIM, now);
            stop_heating();
            g_dbg_heat_trips++;
        }

        if ((g_setpoint_dirty != 0u) && (g_menu_mode == MENU_NONE) &&
            ((uint32_t)(now - g_setpoint_dirty_ms) >= SETPOINT_SAVE_DELAY_MS)) {
            board_watchdog_feed();
            g_dbg_settings_save_ok = (uint8_t)(settings_save(&g_cfg) ? 1u : 0u);
            if (g_dbg_settings_save_ok != 0u) {
                g_dbg_settings_saves++;
                g_setpoint_dirty = 0u;
            } else {
                g_setpoint_dirty_ms = now;
            }
        }

        if ((int32_t)(now - next_control) >= 0) {
            uint32_t poll_start;
            uint32_t cnow;

            next_control = now + CONTROL_PERIOD_MS;

            heater_suspend_for_sample();
            board_delay_us(blanking_us_from_vbus(g_sensors.vbus_mv));
            poll_start = board_uptime_ms();
            sensors_poll(&g_sensors);
            cnow = board_uptime_ms();
            g_dbg_poll_ms = (uint16_t)(cnow - poll_start);

            if ((g_sensors.ok == 0u) && (g_prev_sensor_ok != 0u)) {
                stats_add_fault(FAULT_SEN);
            }
            g_prev_sensor_ok = g_sensors.ok;

            if (g_sensors.ok != 0u) {
                if (g_sensors.tip_open == 0u) {
                    int bad = 0;
                    if ((g_sensors.tip_c < TEMP_MIN_VALID_C) ||
                        (g_sensors.tip_c > TEMP_MAX_VALID_C)) {
                        bad = 1;
                    } else if (g_prev_tip_valid != 0u) {
                        int32_t d = (int32_t)g_sensors.tip_c_x10 - (int32_t)g_prev_tip_x10;
                        if ((d > TEMP_MAX_STEP_X10) || (d < -TEMP_MAX_STEP_X10)) {
                            bad = 1;
                        }
                    }
                    if (bad != 0) {
                        if (g_heat_request != 0u) {
                            stop_heating();
                        }
                        latch_fault(FAULT_SEN, cnow);
                        g_dbg_heat_trips++;
                    }
                    g_prev_tip_x10 = g_sensors.tip_c_x10;
                    g_prev_tip_valid = 1u;
                } else {
                    g_prev_tip_valid = 0u;
                }

                if ((g_heat_request == 0u) && (g_sensors.tip_open == 0u)) {
                    if (g_off_rise_valid == 0u) {
                        g_off_rise_valid = 1u;
                        g_off_rise_base_x10 = g_sensors.tip_c_x10;
                        g_off_rise_start_ms = cnow;
                    } else if ((uint32_t)(cnow - g_off_rise_start_ms) >= OFF_RISE_WINDOW_MS) {
                        if (((int32_t)g_sensors.tip_c_x10 - (int32_t)g_off_rise_base_x10) >=
                            OFF_RISE_LIMIT_X10) {
                            g_fault_block = 1u;
                            latch_fault(FAULT_STK, cnow);
                            g_dbg_heat_trips++;
                        }
                        g_off_rise_base_x10 = g_sensors.tip_c_x10;
                        g_off_rise_start_ms = cnow;
                    }
                } else {
                    g_off_rise_valid = 0u;
                }
            }

            if (g_heat_request != 0u) {
                stats_add_heat_ms(CONTROL_PERIOD_MS);
                g_stats_flush_ms += CONTROL_PERIOD_MS;
                if (g_stats_flush_ms >= STATS_FLUSH_INTERVAL_MS) {
                    g_stats_flush_ms = 0u;
                    stats_flush();
                }
            } else {
                g_stats_flush_ms = 0u;
            }

            if (g_heat_request != 0u) {
                if ((can_heat() == 0) || (g_sensors.tip_c >= TEMP_TRIP_C)) {
                    uint8_t code = (g_sensors.tip_c >= TEMP_TRIP_C) ? FAULT_HOT :
                                   persistent_fault_code();
                    if (code == FAULT_NONE) {
                        code = (g_fault_block != 0u) ? FAULT_STK : FAULT_SEN;
                    }
                    latch_fault(code, cnow);
                    stop_heating();
                    g_dbg_heat_trips++;
                } else {
                    uint16_t duty_cap = duty_cap_from_resistor(g_sensors.vbus_mv);
                    uint16_t max_out = max_power_output(g_sensors.vbus_mv, duty_cap);
                    uint16_t target_c = (uint16_t)g_setpoint_c;
                    uint16_t out;
                    uint16_t target_q4;
                    int noheat_trip = 0;

                    if (g_standby_active != 0u) {
                        if (g_cfg.standby_temp_c < (int16_t)target_c) {
                            target_c = (uint16_t)g_cfg.standby_temp_c;
                        }
                    } else if (g_boost_active != 0u) {
                        int32_t boosted = (int32_t)g_setpoint_c + BOOST_DELTA_C;
                        if (boosted > SETPOINT_MAX_C) {
                            boosted = SETPOINT_MAX_C;
                        }
                        target_c = (uint16_t)boosted;
                    }
                    out = control_step(&g_control, (int16_t)target_c,
                                       g_sensors.tip_c_x10, max_out);

                    if (out > (uint16_t)(max_out / 2u)) {
                        if (g_noheat_ms == 0u) {
                            g_noheat_base_x10 = g_sensors.tip_c_x10;
                        }
                        g_noheat_ms += CONTROL_PERIOD_MS;
                        if (((int32_t)g_sensors.tip_c_x10 - (int32_t)g_noheat_base_x10) >=
                            NOHEAT_MIN_RISE_X10) {
                            g_noheat_ms = 0u;
                        } else if (g_noheat_ms >= NOHEAT_TIMEOUT_MS) {
                            noheat_trip = 1;
                        }
                    } else {
                        g_noheat_ms = 0u;
                    }

                    if (noheat_trip != 0) {
                        latch_fault(FAULT_NOH, cnow);
                        stop_heating();
                        g_dbg_heat_trips++;
                    } else {
                        target_q4 = duty_q4_from_power_output(out, g_sensors.vbus_mv,
                                                               duty_cap);
                        g_dbg_duty_cap = duty_cap;
                        g_dbg_max_out = max_out;
                        g_dbg_duty_target = (uint16_t)(((uint32_t)target_q4 + 8u) / 16u);
                        g_dbg_duty_q4 = target_q4;
                        g_duty_cap_active = duty_cap;
                        g_duty_target_q4 = target_q4;
                        apply_dither_slice();
                        power_average_push(target_q4, g_sensors.vbus_mv, g_sensors.tip_c);
                        next_dither = board_uptime_ms() + DITHER_PERIOD_MS;
                    }
                }
            } else {
                uint16_t cap;
                g_duty_target_q4 = 0u;
                g_duty_acc_q4 = 0u;
                g_dbg_duty_target = 0u;
                g_dbg_duty_q4 = 0u;
                power_average_reset();
                cap = duty_cap_from_resistor(g_sensors.vbus_mv);
                g_dbg_duty_cap = cap;
                g_dbg_max_out = max_power_output(g_sensors.vbus_mv, cap);
                heater_disable();
            }
        }

        if ((int32_t)(now - next_dither) >= 0) {
            next_dither = now + DITHER_PERIOD_MS;
            if (g_heat_request != 0u) {
                apply_dither_slice();
            }
        }

        if ((int32_t)(now - next_display) >= 0) {
            next_display = now + DISPLAY_PERIOD_MS;
            if (g_heat_request != 0u) {
                g_trace_decim++;
                if (g_trace_decim >= 2u) {
                    uint8_t idx = g_trace_idx;
                    g_trace_decim = 0u;
                    g_trace_temp_x10[idx] = g_sensors.tip_c_x10;
                    g_trace_out[idx] = (uint16_t)g_control.last_out;
                    g_trace_duty[idx] = g_dbg_duty_target;
                    g_trace_i[idx] = (int16_t)g_control.last_i;
                    idx++;
                    if (idx >= TRACE_LEN) {
                        idx = 0u;
                    }
                    g_trace_idx = idx;
                    if (g_trace_count < TRACE_LEN) {
                        g_trace_count++;
                    }
                }
            }
            if ((g_menu_mode == MENU_NONE) &&
                ((uint32_t)(now - g_last_ui_ms) >= DISPLAY_DIM_TIMEOUT_MS)) {
                if (g_display_dimmed == 0u) {
                    display_set_contrast(DISPLAY_CONTRAST_DIM);
                    g_display_dimmed = 1u;
                }
            } else if (g_display_dimmed != 0u) {
                display_set_contrast(DISPLAY_CONTRAST_NORMAL);
                g_display_dimmed = 0u;
            }
            render_screen();
            (void)display_flush();
            update_debug();
        }
    }
}
