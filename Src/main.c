#include "board.h"
#include "control.h"
#include "display.h"
#include "heater.h"
#include "input.h"
#include "menu.h"
#include "power.h"
#include "sensors.h"
#include "settings.h"
#include "stats.h"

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
static uint8_t g_standby_active;
static uint32_t g_standby_since_ms;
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

static int can_heat(void)
{
    return (g_sensors.ok != 0u) && (g_sensors.tip_open == 0u) &&
           (g_sensors.vbus_mv >= VBUS_MIN_HEAT_MV) &&
           (g_sensors.vbus_mv <= VBUS_MAX_HEAT_MV) &&
           (g_fault_block == 0u);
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
    g_dbg_menu_mode = menu_mode();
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
    g_dbg_avg_duty_q4 = power_avg_duty_q4();
    g_dbg_power_x10 = power_estimate_x10();
    g_dbg_r_total_mohm = power_r_total_milliohm(g_sensors.tip_c);
}

static void render_screen(void)
{
    char big[4];
    char line[8];
    char *p;

    display_clear();

    if (menu_is_open()) {
        uint8_t idx = menu_index();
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
            menu_value_text(item, mval);
            vw = display_ui_text_width(mval);
            vx = 96 - (int)vw;
            display_draw_ui_text(0, y, (item == idx) ? ">" : " ");
            display_draw_ui_text(8, y, menu_item_name(item, lang));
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
    p = append_uint(p, ((uint32_t)power_avg_duty_q4() * 100u + 9600u) / 19200u, 2, '0');
    p = append_char(p, '%');
    *p = '\0';
    display_draw_text(58, 16, line);

    p = line;
    p = append_char(p, 'P');
    {
        uint32_t power = power_estimate_x10();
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
    power_avg_reset();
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

static void main_apply_settings_and_save(uint32_t now)
{
    g_cfg = *menu_edit();
    apply_settings();
    control_reset(&g_control);
    save_settings();
    if (g_dbg_settings_save_ok == 0u) {
        g_setpoint_dirty = 1u;
        g_setpoint_dirty_ms = now;
    }
}

static void main_reset_settings(uint32_t now)
{
    settings_defaults(&g_cfg);
    apply_settings();
    control_reset(&g_control);
    g_dbg_settings_resets++;
    save_settings();
    if (g_dbg_settings_save_ok == 0u) {
        g_setpoint_dirty = 1u;
        g_setpoint_dirty_ms = now;
    }
}

static void handle_mid_long(uint32_t now)
{
    if (!menu_is_open()) {
        stop_heating();
        menu_enter(&g_cfg, now);
        g_fault_latch_code = FAULT_NONE;
        g_fault_block = 0u;
        g_display_dimmed = 0u;
        display_set_contrast(DISPLAY_CONTRAST_NORMAL);
        note_activity(now);
    } else {
        (void)menu_long_press();
        g_fault_latch_code = FAULT_NONE;
        g_fault_block = 0u;
        main_apply_settings_and_save(now);
    }
}

static void handle_mid_short(uint32_t now)
{
    if (menu_is_open()) {
        menu_event_t ev = menu_short_press(now);
        g_fault_latch_code = FAULT_NONE;
        if (ev == MENU_EVT_APPLY) {
            main_apply_settings_and_save(now);
        } else if (ev == MENU_EVT_RESET_DEFAULT) {
            main_reset_settings(now);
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

static uint8_t main_adjust_is_repeatable(void)
{
    return (uint8_t)((!menu_is_open()) || (menu_adjust_is_repeatable() != 0u));
}

static void adjust_setpoint(uint8_t dir, uint32_t now)
{
    uint8_t left = (dir == 1u) ? 1u : 0u;
    uint8_t right = (dir == 2u) ? 1u : 0u;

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

static void adjust_current(uint8_t dir, uint32_t now)
{
    if (menu_is_open()) {
        menu_adjust(dir, now);
    } else {
        adjust_setpoint(dir, now);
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

            if (!menu_is_open() && (g_sleep_active != 0u)) {
                start_heating(now);
            }

            /* Suppress the single-step adjust when both side keys are held
               together (boost chord). */
            if ((g_input.left == 0u) || (g_input.right == 0u)) {
                uint8_t dir = (left_edge != 0u) ? 1u : 2u;
                adjust_current(dir, now);
                g_adj_dir = dir;
                g_adj_next_ms = now + ADJ_REPEAT_DELAY_MS;
            }
        } else if ((g_input.left == 0u) && (g_input.right == 0u)) {
            g_adj_dir = 0u;
        } else if (g_adj_dir != 0u) {
            uint8_t dir = ((g_input.left != 0u) && (g_input.right == 0u)) ? 1u :
                          (((g_input.right != 0u) && (g_input.left == 0u)) ? 2u : 0u);
            if ((dir != 0u) && (dir == g_adj_dir) &&
                (main_adjust_is_repeatable() != 0u) &&
                ((int32_t)(now - g_adj_next_ms) >= 0)) {
                adjust_current(dir, now);
                g_adj_next_ms = now + ADJ_REPEAT_PERIOD_MS;
                g_last_ui_ms = now;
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
            (!menu_is_open())) {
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

        (void)menu_tick(now);
        if ((!menu_is_open()) && (g_heat_request != 0u)) {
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

        if ((g_setpoint_dirty != 0u) && (!menu_is_open()) &&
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
            board_delay_us(power_blanking_us(g_sensors.vbus_mv));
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
                    uint16_t duty_cap = power_duty_cap(g_sensors.vbus_mv,
                                                       g_sensors.tip_c, g_cfg.power_limit_w);
                    uint16_t max_out = power_max_out(g_sensors.vbus_mv, duty_cap);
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
                        target_q4 = power_duty_q4(out, g_sensors.vbus_mv, duty_cap);
                        g_dbg_duty_cap = duty_cap;
                        g_dbg_max_out = max_out;
                        g_dbg_duty_target = (uint16_t)(((uint32_t)target_q4 + 8u) / 16u);
                        g_dbg_duty_q4 = target_q4;
                        g_duty_cap_active = duty_cap;
                        g_duty_target_q4 = target_q4;
                        apply_dither_slice();
                        power_avg_push(target_q4, g_sensors.vbus_mv, g_sensors.tip_c);
                        next_dither = board_uptime_ms() + DITHER_PERIOD_MS;
                    }
                }
            } else {
                uint16_t cap;
                g_duty_target_q4 = 0u;
                g_duty_acc_q4 = 0u;
                g_dbg_duty_target = 0u;
                g_dbg_duty_q4 = 0u;
                power_avg_reset();
                cap = power_duty_cap(g_sensors.vbus_mv, g_sensors.tip_c, g_cfg.power_limit_w);
                g_dbg_duty_cap = cap;
                g_dbg_max_out = power_max_out(g_sensors.vbus_mv, cap);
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
            if ((!menu_is_open()) &&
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
