#include "board.h"
#include "control.h"
#include "display.h"
#include "heater.h"
#include "input.h"
#include "sensors.h"

#include "py32f0xx.h"

#define CONTROL_PERIOD_MS  100u
#define DISPLAY_PERIOD_MS  200u
#define SETPOINT_DEFAULT_C 200
#define SETPOINT_MIN_C     50
#define SETPOINT_MAX_C     300
#define SETPOINT_STEP_C    10
#define HEAT_TIMEOUT_MS    120000u
#define TEMP_TRIP_C        350
#define VBUS_MIN_HEAT_MV   3500u
#define KEY_LOCKOUT_MS     50u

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
volatile uint32_t g_dbg_heat_blocks;
volatile uint32_t g_dbg_heat_trips;
volatile int16_t g_dbg_tip_c;
volatile int16_t g_dbg_tip_c_x10;
volatile int16_t g_dbg_setpoint_c;
volatile uint16_t g_dbg_pid_out;
volatile int32_t g_dbg_pid_i;
volatile uint16_t g_dbg_poll_ms;

static input_state_t g_input;
static sensors_state_t g_sensors;
static control_t g_control;
static int16_t g_setpoint_c = SETPOINT_DEFAULT_C;
static uint8_t g_heat_request;
static uint32_t g_heat_start_ms;
static uint32_t g_last_key_ms;
static uint8_t g_prev_left;
static uint8_t g_prev_mid;
static uint8_t g_prev_right;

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

static int can_heat(void)
{
    return (g_sensors.ok != 0u) && (g_sensors.tip_open == 0u) &&
           (g_sensors.vbus_mv >= VBUS_MIN_HEAT_MV);
}

/* PID output is normalized to 5V power: out=1000 means 100% duty at 5V.
   At higher VBUS, scale PWM duty by (5V/VBUS)^2 so loop gain and power
   stay constant and keep the same 20% equivalent power ceiling. */
static uint16_t duty_from_power_output(uint16_t out, uint16_t vbus_mv)
{
    uint32_t vd = ((uint32_t)vbus_mv + 50u) / 100u;
    uint32_t max_duty = ((uint32_t)out * HEATER_PWM_PERIOD + 500u) / 1000u;
    uint32_t scaled;

    if (vd < 50u) {
        vd = 50u;
    } else if (vd > 300u) {
        vd = 300u;
    }
    scaled = ((uint32_t)out * 3000u + (vd * vd) / 2u) / (vd * vd);
    if (scaled > max_duty) {
        scaled = max_duty;
    }
    if (scaled > HEATER_PWM_PERIOD) {
        scaled = HEATER_PWM_PERIOD;
    }
    return (uint16_t)scaled;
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
    g_dbg_tip_c = g_sensors.tip_c;
    g_dbg_tip_c_x10 = g_sensors.tip_c_x10;
    g_dbg_setpoint_c = g_setpoint_c;
    g_dbg_pid_out = (uint16_t)g_control.last_out;
    g_dbg_pid_i = g_control.last_i;
}

static void render_screen(void)
{
    char row0[17];
    char row1[17];
    char row2[17];
    char *p;
    uint32_t percent;

    display_clear();

    p = row0;
    p = append_text(p, "C210 PID ");
    p = append_uint(p, (uint32_t)g_setpoint_c, 3, ' ');
    p = append_char(p, ' ');
    p = append_text(p, (g_heat_request != 0u) ? "ON" : "OFF");
    *p = '\0';
    display_draw_text(0, 0, row0);

    p = row1;
    p = append_char(p, 'T');
    if (g_sensors.tip_open != 0u) {
        p = append_char(p, 'O');
        p = append_char(p, 'P');
        p = append_char(p, 'N');
    } else if (g_sensors.tip_c < 0) {
        p = append_char(p, '-');
        p = append_uint(p, (uint32_t)(-g_sensors.tip_c), 2, '0');
    } else {
        p = append_uint(p, (uint32_t)g_sensors.tip_c, 3, ' ');
    }
    p = append_char(p, ' ');
    percent = ((uint32_t)heater_get_duty() * 100u + (HEATER_PWM_PERIOD / 2u)) /
              HEATER_PWM_PERIOD;
    p = append_char(p, 'D');
    p = append_uint(p, percent, 2, '0');
    p = append_char(p, '%');
    p = append_char(p, ' ');
    p = append_char(p, 'V');
    p = append_uint(p, (uint32_t)g_sensors.vbus_mv / 1000u, 1, ' ');
    p = append_char(p, '.');
    p = append_uint(p, ((uint32_t)g_sensors.vbus_mv % 1000u) / 10u, 2, '0');
    *p = '\0';
    display_draw_text(0, 10, row1);

    p = row2;
    p = append_char(p, 'A');
    p = append_uint(p, g_sensors.pa3_raw, 4, '0');
    p = append_char(p, ' ');
    p = append_char(p, 'M');
    if (g_sensors.mcu_c < 0) {
        p = append_char(p, '-');
        p = append_uint(p, (uint32_t)(-g_sensors.mcu_c), 1, '0');
    } else {
        p = append_uint(p, (uint32_t)g_sensors.mcu_c, 2, ' ');
    }
    p = append_char(p, ' ');
    p = append_char(p, 'L');
    p = append_char(p, (char)('0' + g_input.left));
    p = append_char(p, 'M');
    p = append_char(p, (char)('0' + g_input.mid));
    p = append_char(p, 'R');
    p = append_char(p, (char)('0' + g_input.right));
    *p = '\0';
    display_draw_text(0, 20, row2);
}

static void stop_heating(void)
{
    g_heat_request = 0u;
    heater_disable();
    control_reset(&g_control);
}

static void handle_keys(uint32_t now)
{
    if ((uint32_t)(now - g_last_key_ms) >= KEY_LOCKOUT_MS) {
        if ((g_input.mid != 0u) && (g_prev_mid == 0u)) {
            if (g_heat_request != 0u) {
                stop_heating();
            } else if (can_heat()) {
                g_heat_request = 1u;
                g_heat_start_ms = now;
                control_reset(&g_control);
                heater_disable();
            } else {
                g_dbg_heat_blocks++;
            }
            g_last_key_ms = now;
        }

        if ((g_input.right != 0u) && (g_prev_right == 0u)) {
            if ((int32_t)g_setpoint_c + SETPOINT_STEP_C <= SETPOINT_MAX_C) {
                g_setpoint_c = (int16_t)(g_setpoint_c + SETPOINT_STEP_C);
                control_reset(&g_control);
            }
            g_last_key_ms = now;
        }

        if ((g_input.left != 0u) && (g_prev_left == 0u)) {
            if ((int32_t)g_setpoint_c - SETPOINT_STEP_C >= SETPOINT_MIN_C) {
                g_setpoint_c = (int16_t)(g_setpoint_c - SETPOINT_STEP_C);
            } else {
                g_setpoint_c = SETPOINT_MIN_C;
            }
            control_reset(&g_control);
            g_last_key_ms = now;
        }
    }

    g_prev_left = g_input.left;
    g_prev_mid = g_input.mid;
    g_prev_right = g_input.right;
}

int main(void)
{
    uint32_t now;
    uint32_t next_control;
    uint32_t next_display;

    board_init();
    input_init();
    sensors_init();
    heater_init();
    control_reset(&g_control);

    (void)display_init();
    g_dbg_display_ok = display_is_ok();

    input_poll(&g_input);
    g_prev_left = g_input.left;
    g_prev_mid = g_input.mid;
    g_prev_right = g_input.right;

    sensors_poll(&g_sensors);
    render_screen();
    (void)display_flush();
    update_debug();

    now = board_uptime_ms();
    next_control = now + CONTROL_PERIOD_MS;
    next_display = now + DISPLAY_PERIOD_MS;

    for (;;) {
        __WFI();
        input_poll(&g_input);
        now = board_uptime_ms();
        handle_keys(now);

        if ((g_heat_request != 0u) &&
            ((uint32_t)(now - g_heat_start_ms) >= HEAT_TIMEOUT_MS)) {
            stop_heating();
            g_dbg_heat_trips++;
        }

        if ((int32_t)(now - next_control) >= 0) {
            uint32_t poll_start;

            next_control = now + CONTROL_PERIOD_MS;

            heater_suspend_for_sample();
            board_delay_us(HEATER_BLANKING_US);
            poll_start = board_uptime_ms();
            sensors_poll(&g_sensors);
            g_dbg_poll_ms = (uint16_t)(board_uptime_ms() - poll_start);

            if (g_heat_request != 0u) {
                if ((can_heat() == 0) || (g_sensors.tip_c >= TEMP_TRIP_C)) {
                    stop_heating();
                    g_dbg_heat_trips++;
                } else {
                    uint16_t out = control_step(&g_control, g_setpoint_c,
                                                g_sensors.tip_c_x10,
                                                CONTROL_MAX_OUTPUT);
                    uint16_t duty = duty_from_power_output(out, g_sensors.vbus_mv);
                    heater_set_duty(duty);
                }
            } else {
                heater_disable();
            }
        }

        if ((int32_t)(now - next_display) >= 0) {
            next_display = now + DISPLAY_PERIOD_MS;
            render_screen();
            (void)display_flush();
            update_debug();
        }
    }
}
