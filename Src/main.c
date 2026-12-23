#include "board.h"
#include "display.h"
#include "heater.h"
#include "input.h"
#include "sensors.h"

#include "py32f0xx.h"

#define TEST_DUTY_STEP        60u
#define TEST_DUTY_MAX         240u
#define TEST_KEY_LOCKOUT_MS   50u
#define TEST_HEAT_TIMEOUT_MS  60000u
#define VBUS_MIN_HEAT_MV      3500u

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

static input_state_t g_input;
static sensors_state_t g_sensors;
static uint16_t g_test_duty = TEST_DUTY_STEP;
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
    p = append_text(p, "C210 HEAT V1 ");
    p = append_text(p, ((g_heat_request != 0u) && (heater_is_enabled() != 0u)) ? "ON" : "OFF");
    *p = '\0';
    display_draw_text(0, 0, row0);

    p = row1;
    p = append_char(p, 'V');
    p = append_uint(p, (uint32_t)g_sensors.vbus_mv / 1000u, 1, ' ');
    p = append_char(p, '.');
    p = append_uint(p, ((uint32_t)g_sensors.vbus_mv % 1000u) / 10u, 2, '0');
    p = append_char(p, ' ');
    p = append_char(p, 'L');
    p = append_char(p, (char)('0' + g_input.left));
    p = append_char(p, 'M');
    p = append_char(p, (char)('0' + g_input.mid));
    p = append_char(p, 'R');
    p = append_char(p, (char)('0' + g_input.right));
    p = append_char(p, 'U');
    p = append_char(p, (char)('0' + g_input.u10_level));
    *p = '\0';
    display_draw_text(0, 10, row1);

    p = row2;
    percent = ((uint32_t)g_test_duty * 100u + (HEATER_PWM_PERIOD / 2u)) / HEATER_PWM_PERIOD;
    p = append_char(p, 'D');
    p = append_uint(p, percent, 2, '0');
    p = append_char(p, '%');
    p = append_char(p, ' ');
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
    p = append_char(p, 'M');
    if (g_sensors.mcu_c < 0) {
        p = append_char(p, '-');
        p = append_uint(p, (uint32_t)(-g_sensors.mcu_c), 1, '0');
    } else {
        p = append_uint(p, (uint32_t)g_sensors.mcu_c, 2, ' ');
    }
    *p = '\0';
    display_draw_text(0, 20, row2);
}

static void stop_heating(void)
{
    g_heat_request = 0u;
    heater_disable();
}

static void handle_keys(uint32_t now)
{
    uint8_t duty_changed = 0;

    if ((uint32_t)(now - g_last_key_ms) >= TEST_KEY_LOCKOUT_MS) {
        if ((g_input.mid != 0u) && (g_prev_mid == 0u)) {
            if (g_heat_request != 0u) {
                stop_heating();
            } else if (g_test_duty != 0u) {
                if (can_heat()) {
                    g_heat_request = 1u;
                    g_heat_start_ms = now;
                    heater_set_duty(g_test_duty);
                } else {
                    g_dbg_heat_blocks++;
                }
            }
            g_last_key_ms = now;
        }

        if ((g_input.right != 0u) && (g_prev_right == 0u)) {
            if ((uint32_t)g_test_duty + TEST_DUTY_STEP <= TEST_DUTY_MAX) {
                g_test_duty = (uint16_t)(g_test_duty + TEST_DUTY_STEP);
                duty_changed = 1u;
            }
            g_last_key_ms = now;
        }

        if ((g_input.left != 0u) && (g_prev_left == 0u)) {
            if (g_test_duty >= TEST_DUTY_STEP) {
                g_test_duty = (uint16_t)(g_test_duty - TEST_DUTY_STEP);
            } else {
                g_test_duty = 0u;
            }
            duty_changed = 1u;
            g_last_key_ms = now;
        }
    }

    if (duty_changed != 0u) {
        if (g_test_duty == 0u) {
            stop_heating();
        } else if (g_heat_request != 0u) {
            if (can_heat()) {
                heater_set_duty(g_test_duty);
            } else {
                stop_heating();
            }
        }
    }

    g_prev_left = g_input.left;
    g_prev_mid = g_input.mid;
    g_prev_right = g_input.right;
}

int main(void)
{
    uint32_t next_update;

    board_init();
    input_init();
    sensors_init();
    heater_init();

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

    next_update = board_uptime_ms() + 200u;
    for (;;) {
        uint32_t now;

        __WFI();
        input_poll(&g_input);
        now = board_uptime_ms();
        handle_keys(now);

        if ((g_heat_request != 0u) &&
            ((uint32_t)(now - g_heat_start_ms) >= TEST_HEAT_TIMEOUT_MS)) {
            stop_heating();
        }

        if ((int32_t)(now - next_update) >= 0) {
            next_update += 200u;

            heater_suspend_for_sample();
            board_delay_us(HEATER_BLANKING_US);
            sensors_poll(&g_sensors);

            if (g_heat_request != 0u) {
                if (can_heat()) {
                    heater_resume_after_sample();
                } else {
                    stop_heating();
                }
            } else {
                heater_disable();
            }

            render_screen();
            (void)display_flush();
            update_debug();
        }
    }
}
