#include "board.h"
#include "display.h"
#include "input.h"
#include "sensors.h"

#include "py32f0xx.h"

volatile uint32_t g_dbg_uptime_ms;
volatile uint16_t g_dbg_pa3_raw;
volatile uint16_t g_dbg_vbus_mv;
volatile uint16_t g_dbg_mcu_raw;
volatile uint8_t g_dbg_display_ok;
volatile uint8_t g_dbg_sensor_ok;
volatile uint8_t g_dbg_keys;
volatile uint8_t g_dbg_u10_level;
volatile uint32_t g_dbg_u10_events;

static input_state_t g_input;
static sensors_state_t g_sensors;

static char *append_char(char *p, char c)
{
    *p++ = c;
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

static void render_screen(void)
{
    char row1[17];
    char row2[17];
    char *p;

    display_clear();
    display_draw_text(0, 0, "C210 BRINGUP V0");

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
    p = append_char(p, 'A');
    p = append_uint(p, g_sensors.pa3_raw, 4, '0');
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

int main(void)
{
    uint32_t next_update;

    board_init();
    input_init();
    sensors_init();

    (void)display_init();
    g_dbg_display_ok = display_is_ok();

    input_poll(&g_input);
    sensors_poll(&g_sensors);
    render_screen();
    (void)display_flush();

    g_dbg_uptime_ms = board_uptime_ms();
    g_dbg_pa3_raw = g_sensors.pa3_raw;
    g_dbg_vbus_mv = g_sensors.vbus_mv;
    g_dbg_mcu_raw = g_sensors.mcu_raw;
    g_dbg_sensor_ok = g_sensors.ok;
    g_dbg_keys = (uint8_t)((g_input.left << 0) | (g_input.mid << 1) |
                           (g_input.right << 2));
    g_dbg_u10_level = g_input.u10_level;
    g_dbg_u10_events = g_input.u10_low_events;

    next_update = board_uptime_ms() + 200u;
    for (;;) {
        __WFI();
        input_poll(&g_input);

        if ((int32_t)(board_uptime_ms() - next_update) >= 0) {
            next_update += 200u;

            sensors_poll(&g_sensors);
            render_screen();
            (void)display_flush();

            g_dbg_uptime_ms = board_uptime_ms();
            g_dbg_pa3_raw = g_sensors.pa3_raw;
            g_dbg_vbus_mv = g_sensors.vbus_mv;
            g_dbg_mcu_raw = g_sensors.mcu_raw;
            g_dbg_sensor_ok = g_sensors.ok;
            g_dbg_keys = (uint8_t)((g_input.left << 0) | (g_input.mid << 1) |
                                   (g_input.right << 2));
            g_dbg_u10_level = g_input.u10_level;
            g_dbg_u10_events = g_input.u10_low_events;
        }
    }
}
