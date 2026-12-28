#include "board.h"
#include "control.h"
#include "display.h"
#include "heater.h"
#include "input.h"
#include "menu.h"
#include "power.h"
#include "safety.h"
#include "sensors.h"
#include "settings.h"
#include "stats.h"
#include "ui.h"

#include "py32f0xx.h"

#define CONTROL_PERIOD_MS       200u
#define CONTROL_PERIOD_HIGH_MS  100u
#define CONTROL_PERIOD_LOW_MS   200u
#define CONTROL_SAMPLE_OFFSET_HIGH_MS 88u
#define CONTROL_SAMPLE_OFFSET_LOW_MS  185u
#define DUTY_MODE_HIGH_Q4       2304u /* 12% of 19200 */
#define DUTY_MODE_LOW_Q4        1344u /* 7% of 19200 */
#define THERMAL_GRACE_MS        5000u
#define THERMAL_HOLD_MS         60000u
#define DISPLAY_PERIOD_MS  200u
#define SETPOINT_DEFAULT_C 200
#define SETPOINT_MIN_C     50
#define SETPOINT_MAX_C     SETTINGS_MAX_SETPOINT_C
#define SETPOINT_STEP_C    5
#define HEAT_TIMEOUT_MS    600000u
#define TEMP_TRIP_C        430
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
#define STATS_FLUSH_INTERVAL_MS 300000u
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
volatile uint8_t g_dbg_ctrl_seq;
volatile uint8_t g_dbg_thermal_hold;
volatile uint16_t g_dbg_thermal_over_ms;
volatile uint8_t g_dbg_thermal_hold_s;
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
static uint32_t g_stats_flush_ms;
static int32_t g_disp_temp_x10;
static uint8_t g_disp_temp_valid;
static uint32_t g_ctrl_period_ms = CONTROL_PERIOD_MS;
static uint8_t g_ctrl_high_mode;
static uint8_t g_prev_ctrl_valid;
static uint32_t g_prev_ctrl_ms;
static uint8_t g_thermal_hold_active;
static uint16_t g_thermal_over_ms;
static uint16_t g_thermal_hold_ms;

static void note_activity(uint32_t now)
{
    g_last_activity_ms = now;
    g_last_ui_ms = now;
    if ((g_standby_active != 0u) && (g_heat_request != 0u)) {
        g_standby_active = 0u;
    }
}

static void apply_single_pulse(uint16_t target_q4)
{
    uint32_t period_ms = g_ctrl_high_mode ? (CONTROL_PERIOD_HIGH_MS - 4u)
                                          : (CONTROL_PERIOD_LOW_MS - 4u);
    uint32_t period_ticks = (period_ms * 1000u) / HEATER_TICK_US;
    /* Use the cold-resistance lower bound for input-current limiting: the
       hot R(T) model is not externally calibrated, so relying on its rise
       can let the actual burst envelope exceed the charger rating when the
       cartridge resistance stays lower at temperature. */
    uint32_t r_mohm = (uint32_t)power_r_total_milliohm(25);
    uint32_t ima;
    uint32_t local_duty;
    uint32_t burst_ticks;
    uint32_t max_burst_ms;
    uint32_t max_burst_ticks;
    uint32_t avg_q4;
    uint32_t i_limit_ma;

    if (period_ticks == 0u) {
        period_ticks = HEATER_PERIOD_TICKS;
    }
    if (r_mohm == 0u) {
        r_mohm = 2800u;
    }
    /* Charger rating: 20 V rail 3.25 A max, apply 3.1 A envelope with margin
       for charger tolerance/LDO load (5/9/12/15 V rails 3 A). Limit the
       20 kHz carrier duty so the burst envelope input current stays bounded. */
    i_limit_ma = (g_sensors.vbus_mv >= 18000u) ? 3100u : 3000u;
    ima = ((uint32_t)g_sensors.vbus_mv * 1000u) / r_mohm;
    if (ima == 0u) {
        local_duty = HEATER_PWM_PERIOD;
    } else {
        local_duty = (i_limit_ma * HEATER_PWM_PERIOD) / ima;
        if (local_duty > HEATER_PWM_PERIOD) {
            local_duty = HEATER_PWM_PERIOD;
        }
        if (local_duty < 1u) {
            local_duty = 1u;
        }
    }
    /* High-power mode uses the charger-safe 100 ms envelope (20 V <=75 ms
       burst); lower rails keep 3 A envelope and can burst up to 86 ms.
       Low-power steady mode uses 200 ms and leaves ~120-180 ms silent before
       sampling so the 20 V PA3 tail has fully decayed. */
    if (g_ctrl_high_mode) {
        max_burst_ms = (g_sensors.vbus_mv >= 18000u) ? 75u : 86u;
    } else {
        max_burst_ms = (g_sensors.vbus_mv >= 9000u) ? 165u : 183u;
    }
    max_burst_ticks = (max_burst_ms * 1000u) / HEATER_TICK_US;

    burst_ticks = ((uint32_t)target_q4 * period_ticks +
                   (16u * local_duty) / 2u) /
                  (16u * local_duty);
    if (burst_ticks > max_burst_ticks) {
        burst_ticks = max_burst_ticks;
    }
    if (burst_ticks > 65534u) {
        burst_ticks = 65534u;
    }

    heater_start_burst((uint16_t)local_duty, burst_ticks);
    avg_q4 = (16u * local_duty * burst_ticks + period_ticks / 2u) / period_ticks;
    if (avg_q4 > 19200u) {
        avg_q4 = 19200u;
    }
    g_dbg_duty_q4 = (uint16_t)avg_q4;
    g_dbg_duty_target = (uint16_t)((avg_q4 + 8u) / 16u);
    power_avg_push(g_dbg_duty_q4, g_sensors.vbus_mv, g_sensors.tip_c);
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
    g_dbg_fault_code = safety_active_fault(&g_sensors, board_uptime_ms());
    g_dbg_display_dimmed = g_display_dimmed;
    g_dbg_avg_duty_q4 = power_avg_duty_q4();
    g_dbg_power_x10 = power_estimate_x10();
    g_dbg_r_total_mohm = power_r_total_milliohm(g_sensors.tip_c);
    g_dbg_thermal_hold = g_thermal_hold_active;
    g_dbg_thermal_over_ms = g_thermal_over_ms;
    g_dbg_thermal_hold_s = (uint8_t)((g_thermal_hold_ms + 999u) / 1000u);
}

static void update_display_temp(void)
{
    if ((g_sensors.ok == 0u) || (g_sensors.tip_open != 0u)) {
        g_disp_temp_valid = 0u;
        return;
    }
    if (g_disp_temp_valid == 0u) {
        g_disp_temp_x10 = g_sensors.tip_c_x10;
        g_disp_temp_valid = 1u;
    } else {
        /* Display-only EMA (alpha = 1/2 per 200 ms low-power period,
           alpha = 1/4 per 100 ms high-power period). */
        uint32_t shift = (g_ctrl_period_ms <= 150u) ? 2u : 1u;
        int32_t diff = (int32_t)g_sensors.tip_c_x10 - g_disp_temp_x10;
        if (diff >= 0) {
            g_disp_temp_x10 += diff >> shift;
        } else {
            g_disp_temp_x10 -= (-diff) >> shift;
        }
    }
}

static int16_t display_temp_c(void)
{
    int32_t t = g_disp_temp_x10;

    if (t >= 0) {
        return (int16_t)((uint32_t)(t + 5) / 10u);
    }
    return (int16_t)-(int32_t)(((uint32_t)(-t) + 5u) / 10u);
}

static void build_view(ui_view_t *v)
{
    uint32_t now = board_uptime_ms();

    v->menu_open = menu_is_open();
    v->menu_index = menu_index();
    v->language = g_cfg.language;
    v->fault_code = safety_active_fault(&g_sensors, now);
    if (g_disp_temp_valid != 0u) {
        v->tip_c = display_temp_c();
    } else {
        v->tip_c = g_sensors.tip_c;
    }
    if (g_heat_request != 0u) {
        if (g_standby_active != 0u) {
            v->state = UI_STATE_STANDBY;
            v->shown_setpoint_c = (uint16_t)g_cfg.standby_temp_c;
        } else if (g_boost_active != 0u) {
            int32_t boosted = (int32_t)g_setpoint_c + BOOST_DELTA_C;
            if (boosted > SETPOINT_MAX_C) {
                boosted = SETPOINT_MAX_C;
            }
            v->state = UI_STATE_BOOST;
            v->shown_setpoint_c = (uint16_t)boosted;
        } else {
            v->state = UI_STATE_ON;
            v->shown_setpoint_c = (uint16_t)g_setpoint_c;
        }
    } else if (g_sleep_active != 0u) {
        v->state = UI_STATE_SLEEP;
        v->shown_setpoint_c = (uint16_t)g_setpoint_c;
    } else {
        v->state = UI_STATE_OFF;
        v->shown_setpoint_c = (uint16_t)g_setpoint_c;
    }
    v->vbus_mv = g_sensors.vbus_mv;
    v->avg_duty_q4 = power_avg_duty_q4();
    v->power_x10 = power_estimate_x10();
}

static void trace_reset(void);

static void clear_heater_output(void)
{
    heater_disable();
    control_reset(&g_control);
    g_prev_ctrl_valid = 0u;
    g_ctrl_high_mode = 0u;
    g_ctrl_period_ms = CONTROL_PERIOD_MS;
    g_thermal_hold_active = 0u;
    g_thermal_over_ms = 0u;
    g_thermal_hold_ms = 0u;
    g_dbg_duty_target = 0u;
    g_dbg_duty_q4 = 0u;
    g_boost_active = 0u;
    safety_monitor_reset();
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
    if (safety_can_heat(&g_sensors) == 0u) {
        uint8_t code = safety_persistent_fault(&g_sensors);
        if (code == FAULT_NONE) {
            code = (safety_fault_blocked() != 0u) ? FAULT_STK : FAULT_SEN;
        }
        safety_latch_blocked(code, now);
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
        safety_clear_faults();
        g_display_dimmed = 0u;
        display_set_contrast(DISPLAY_CONTRAST_NORMAL);
        note_activity(now);
    } else {
        (void)menu_long_press();
        safety_clear_faults();
        main_apply_settings_and_save(now);
    }
}

static void handle_mid_short(uint32_t now)
{
    if (menu_is_open()) {
        menu_event_t ev = menu_short_press(now);
        safety_clear_latch();
        if (ev == MENU_EVT_APPLY) {
            main_apply_settings_and_save(now);
        } else if (ev == MENU_EVT_RESET_DEFAULT) {
            main_reset_settings(now);
        }
    } else if (g_sleep_active != 0u) {
        safety_clear_faults();
        start_heating(now);
    } else if (g_heat_request != 0u) {
        safety_clear_latch();
        stop_heating();
    } else {
        safety_clear_faults();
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
            safety_clear_faults();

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
    update_display_temp();
    {
        ui_view_t view;
        build_view(&view);
        ui_render(&view);
    }
    (void)display_flush();
    update_debug();

    now = board_uptime_ms();
    next_control = now + CONTROL_PERIOD_MS;
    next_display = now + DISPLAY_PERIOD_MS;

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
            safety_latch_fault(FAULT_TIM, now);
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
            uint32_t ctrl_period_ms = CONTROL_PERIOD_MS;
            uint32_t now_ctrl = board_uptime_ms();

            if (g_prev_ctrl_valid != 0u) {
                uint32_t dt = now_ctrl - g_prev_ctrl_ms;
                if ((dt >= 50u) && (dt <= 300u)) {
                    ctrl_period_ms = dt;
                }
            }
            g_prev_ctrl_ms = now_ctrl;
            g_prev_ctrl_valid = 1u;

            heater_suspend_for_sample();
            poll_start = board_uptime_ms();
            sensors_poll(&g_sensors);
            update_display_temp();
            cnow = board_uptime_ms();
            g_dbg_poll_ms = (uint16_t)(cnow - poll_start);

            {
                uint8_t safety_trips = safety_monitor_sensors(
                    &g_sensors, cnow, (uint8_t)((g_heat_request != 0u) ? 1u : 0u),
                    (uint16_t)ctrl_period_ms);
                if ((safety_trips & SAFETY_TRIP_SEN) != 0u) {
                    if (g_heat_request != 0u) {
                        stop_heating();
                    }
                    g_dbg_heat_trips++;
                }
                if ((safety_trips & SAFETY_TRIP_STK) != 0u) {
                    g_dbg_heat_trips++;
                }
            }

            if (g_heat_request != 0u) {
                stats_add_heat_ms(ctrl_period_ms);
                g_stats_flush_ms += ctrl_period_ms;
                if (g_stats_flush_ms >= STATS_FLUSH_INTERVAL_MS) {
                    g_stats_flush_ms = 0u;
                    stats_flush();
                }
            } else {
                g_stats_flush_ms = 0u;
            }

            if (g_heat_request != 0u) {
                if ((safety_can_heat(&g_sensors) == 0u) ||
                    (g_sensors.tip_c >= TEMP_TRIP_C)) {
                    uint8_t code = (g_sensors.tip_c >= TEMP_TRIP_C) ? FAULT_HOT :
                                   safety_persistent_fault(&g_sensors);
                    if (code == FAULT_NONE) {
                        code = (safety_fault_blocked() != 0u) ? FAULT_STK : FAULT_SEN;
                    }
                    safety_latch_fault(code, cnow);
                    stop_heating();
                    g_dbg_heat_trips++;
                } else {
                    uint16_t thermal_cap = power_thermal_duty_cap(g_sensors.vbus_mv,
                                                                  g_sensors.tip_c);
                    uint16_t watt_cap = power_watt_duty_cap(g_sensors.vbus_mv,
                                                            g_sensors.tip_c,
                                                            g_cfg.power_limit_w);
                    uint16_t base_cap = (watt_cap < thermal_cap) ? watt_cap : thermal_cap;
                    uint8_t thermal_hold = g_thermal_hold_active;
                    uint8_t thermal_grace;
                    uint16_t duty_cap;
                    uint16_t base_max_out = power_max_out(g_sensors.vbus_mv, base_cap);
                    uint16_t max_out;
                    uint16_t target_c = (uint16_t)g_setpoint_c;
                    uint16_t out;
                    uint16_t target_q4;
                    int noheat_trip = 0;

                    if (thermal_hold != 0u) {
                        if (g_thermal_hold_ms <= (uint16_t)(THERMAL_HOLD_MS - ctrl_period_ms)) {
                            g_thermal_hold_ms = (uint16_t)(g_thermal_hold_ms + ctrl_period_ms);
                        } else {
                            g_thermal_hold_ms = THERMAL_HOLD_MS;
                        }
                        if (g_thermal_hold_ms >= THERMAL_HOLD_MS) {
                            thermal_hold = 0u;
                            g_thermal_hold_active = 0u;
                            g_thermal_hold_ms = 0u;
                            g_thermal_over_ms = 0u;
                        }
                    }
                    thermal_grace = (uint8_t)((thermal_hold == 0u) &&
                                              (g_thermal_over_ms > 0u) &&
                                              (thermal_cap < watt_cap));
                    duty_cap = (thermal_grace != 0u) ? watt_cap : base_cap;
                    max_out = (thermal_grace != 0u)
                                  ? power_max_out(g_sensors.vbus_mv, watt_cap)
                                  : base_max_out;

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
                    /* Keep PID gain scaling and integral reference fixed at
                       base_max_out (min(thermal, watt)); during thermal-budget
                       grace only out_limit is raised to the watt cap, so the
                       output is continuous when grace starts/exits. */
                    out = control_step(&g_control, (int16_t)target_c,
                                       g_sensors.tip_c_x10, base_max_out,
                                       max_out, (uint16_t)ctrl_period_ms);

                    noheat_trip = (int)safety_monitor_heating(
                        &g_sensors, out, max_out, (uint16_t)ctrl_period_ms, cnow);

                    if (noheat_trip != 0) {
                        stop_heating();
                        g_dbg_heat_trips++;
                    } else {
                        uint32_t now_pulse = board_uptime_ms();
                        uint32_t sample_offset_ms;
                        target_q4 = power_duty_q4(out, g_sensors.vbus_mv, duty_cap);

                        if ((thermal_hold == 0u) && (thermal_cap < watt_cap)) {
                            int over_budget = (g_control.last_req_out >
                                               (int32_t)base_max_out) ? 1 : 0;
                            if (over_budget != 0) {
                                uint32_t next_ms = (uint32_t)g_thermal_over_ms + ctrl_period_ms;
                                if (next_ms >= THERMAL_GRACE_MS) {
                                    next_ms = THERMAL_GRACE_MS;
                                }
                                g_thermal_over_ms = (uint16_t)next_ms;
                            } else {
                                g_thermal_over_ms = 0u;
                            }
                            if (g_thermal_over_ms >= THERMAL_GRACE_MS) {
                                g_thermal_hold_active = 1u;
                                g_thermal_hold_ms = 0u;
                                thermal_grace = 0u;
                                duty_cap = base_cap;
                                max_out = base_max_out;
                                if (out > max_out) {
                                    out = max_out;
                                    g_control.last_out = (int32_t)out;
                                }
                                if ((uint32_t)target_q4 > (uint32_t)duty_cap * 16u) {
                                    target_q4 = (uint16_t)((uint32_t)duty_cap * 16u);
                                }
                            }
                        } else if (thermal_cap >= watt_cap) {
                            g_thermal_over_ms = 0u;
                        }

                        if (g_ctrl_high_mode != 0u) {
                            if (target_q4 < DUTY_MODE_LOW_Q4) {
                                g_ctrl_high_mode = 0u;
                            }
                        } else {
                            if (target_q4 > DUTY_MODE_HIGH_Q4) {
                                g_ctrl_high_mode = 1u;
                            }
                        }
                        g_ctrl_period_ms = g_ctrl_high_mode ? CONTROL_PERIOD_HIGH_MS
                                                            : CONTROL_PERIOD_LOW_MS;
                        sample_offset_ms = g_ctrl_high_mode
                                               ? CONTROL_SAMPLE_OFFSET_HIGH_MS
                                               : CONTROL_SAMPLE_OFFSET_LOW_MS;
                        g_dbg_duty_cap = duty_cap;
                        g_dbg_max_out = max_out;
                        apply_single_pulse(target_q4);
                        next_control = now_pulse + sample_offset_ms;
                    }
                }
            } else {
                uint16_t cap;
                g_prev_ctrl_valid = 0u;
                g_ctrl_high_mode = 0u;
                g_ctrl_period_ms = CONTROL_PERIOD_MS;
                g_dbg_duty_target = 0u;
                g_dbg_duty_q4 = 0u;
                power_avg_reset();
                cap = power_duty_cap(g_sensors.vbus_mv, g_sensors.tip_c, g_cfg.power_limit_w);
                g_dbg_duty_cap = cap;
                g_dbg_max_out = power_max_out(g_sensors.vbus_mv, cap);
                heater_disable();
                next_control = now + ctrl_period_ms;
            }
            if (g_heat_request == 0u) {
                next_control = now + ctrl_period_ms;
            }
            update_debug();
            g_dbg_ctrl_seq++;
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
            {
                ui_view_t view;
                build_view(&view);
                ui_render(&view);
            }
            (void)display_flush();
            update_debug();
        }
    }
}
