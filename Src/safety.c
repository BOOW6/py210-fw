#include "safety.h"

#include "stats.h"

#define VBUS_MIN_HEAT_MV   3500u
#define VBUS_MAX_HEAT_MV   22000u
#define TEMP_MIN_VALID_C   (-50)
#define TEMP_MAX_VALID_C   600
#define TEMP_MAX_STEP_X10  1000 /* 100 C per 100 ms: above real 20V ramp, catches gross glitches */
#define NOHEAT_TIMEOUT_MS  10000u
#define NOHEAT_MIN_RISE_X10 50
#define OFF_RISE_WINDOW_MS 5000u
#define OFF_RISE_LIMIT_X10 100
#define FAULT_LATCH_MS     5000u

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

uint8_t safety_persistent_fault(const sensors_state_t *sensors)
{
    if (sensors->ok == 0u) {
        return FAULT_SEN;
    }
    if (sensors->tip_open != 0u) {
        return FAULT_OPN;
    }
    if (sensors->vbus_mv > VBUS_MAX_HEAT_MV) {
        return FAULT_OVP;
    }
    if (sensors->vbus_mv < VBUS_MIN_HEAT_MV) {
        return FAULT_LOV;
    }
    return FAULT_NONE;
}

uint8_t safety_active_fault(const sensors_state_t *sensors, uint32_t now)
{
    uint8_t code = safety_persistent_fault(sensors);

    if (code != FAULT_NONE) {
        return code;
    }
    if ((g_fault_latch_code != FAULT_NONE) &&
        ((uint32_t)(now - g_fault_latch_ms) < FAULT_LATCH_MS)) {
        return g_fault_latch_code;
    }
    return FAULT_NONE;
}

const char *safety_fault_text(uint8_t code)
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

void safety_latch_fault(uint8_t code, uint32_t now)
{
    g_fault_latch_code = code;
    g_fault_latch_ms = now;
    stats_add_fault(code);
    stats_flush();
}

void safety_latch_blocked(uint8_t code, uint32_t now)
{
    g_fault_latch_code = code;
    g_fault_latch_ms = now;
    stats_add_fault(code);
}

void safety_clear_latch(void)
{
    g_fault_latch_code = FAULT_NONE;
}

void safety_clear_faults(void)
{
    g_fault_latch_code = FAULT_NONE;
    g_fault_block = 0u;
}

uint8_t safety_fault_blocked(void)
{
    return g_fault_block;
}

uint8_t safety_can_heat(const sensors_state_t *sensors)
{
    return (uint8_t)((sensors->ok != 0u) && (sensors->tip_open == 0u) &&
                     (sensors->vbus_mv >= VBUS_MIN_HEAT_MV) &&
                     (sensors->vbus_mv <= VBUS_MAX_HEAT_MV) &&
                     (g_fault_block == 0u));
}

void safety_monitor_reset(void)
{
    g_noheat_ms = 0u;
    g_prev_tip_valid = 0u;
    g_off_rise_valid = 0u;
}

uint8_t safety_monitor_sensors(const sensors_state_t *sensors, uint32_t now,
                               uint8_t heating, uint16_t step_ms)
{
    uint8_t trips = 0u;

    if ((sensors->ok == 0u) && (g_prev_sensor_ok != 0u)) {
        stats_add_fault(FAULT_SEN);
    }
    g_prev_sensor_ok = sensors->ok;

    if (sensors->ok != 0u) {
        if (sensors->tip_open == 0u) {
            int bad = 0;
            if ((sensors->tip_c < TEMP_MIN_VALID_C) ||
                (sensors->tip_c > TEMP_MAX_VALID_C)) {
                bad = 1;
            } else if (g_prev_tip_valid != 0u) {
                uint32_t dt_ms = (step_ms == 0u) ? 100u : (uint32_t)step_ms;
                int32_t d = (int32_t)sensors->tip_c_x10 - (int32_t)g_prev_tip_x10;
                int32_t limit = (int32_t)(((uint32_t)TEMP_MAX_STEP_X10 * dt_ms) / 100u);
                if ((d > limit) || (d < -limit)) {
                    bad = 1;
                }
            }
            if (bad != 0) {
                safety_latch_fault(FAULT_SEN, now);
                trips |= SAFETY_TRIP_SEN;
            }
            g_prev_tip_x10 = sensors->tip_c_x10;
            g_prev_tip_valid = 1u;
        } else {
            g_prev_tip_valid = 0u;
        }

        if ((heating == 0u) && (sensors->tip_open == 0u)) {
            if (g_off_rise_valid == 0u) {
                g_off_rise_valid = 1u;
                g_off_rise_base_x10 = sensors->tip_c_x10;
                g_off_rise_start_ms = now;
            } else if ((uint32_t)(now - g_off_rise_start_ms) >= OFF_RISE_WINDOW_MS) {
                if (((int32_t)sensors->tip_c_x10 - (int32_t)g_off_rise_base_x10) >=
                    OFF_RISE_LIMIT_X10) {
                    g_fault_block = 1u;
                    safety_latch_fault(FAULT_STK, now);
                    trips |= SAFETY_TRIP_STK;
                }
                g_off_rise_base_x10 = sensors->tip_c_x10;
                g_off_rise_start_ms = now;
            }
        } else {
            g_off_rise_valid = 0u;
        }
    }
    return trips;
}

uint8_t safety_monitor_heating(const sensors_state_t *sensors, uint16_t out,
                               uint16_t max_out, uint16_t step_ms, uint32_t now)
{
    if (out > (uint16_t)(max_out / 2u)) {
        if (g_noheat_ms == 0u) {
            g_noheat_base_x10 = sensors->tip_c_x10;
        }
        g_noheat_ms += step_ms;
        if (((int32_t)sensors->tip_c_x10 - (int32_t)g_noheat_base_x10) >=
            NOHEAT_MIN_RISE_X10) {
            g_noheat_ms = 0u;
        } else if (g_noheat_ms >= NOHEAT_TIMEOUT_MS) {
            safety_latch_fault(FAULT_NOH, now);
            return 1u;
        }
    } else {
        g_noheat_ms = 0u;
    }
    return 0u;
}
