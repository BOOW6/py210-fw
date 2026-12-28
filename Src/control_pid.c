#include "control.h"

/* Output is in 0.1% of 5V full power (1000 = 100% at 5V). */
#define CONTROL_KP 25
#define CONTROL_KI 100
#define CONTROL_KD 15
#define CONTROL_NEAR_E10 250 /* accumulate integral within +/-25 C */
#define CONTROL_I_DIV 4
/* Absolute integral ceiling in 0.1% of 5V full-power units. Steady loss at
   300 C is only ~300 units; capping at 512 (~4 W) prevents 20V windup with
   the wider +/-25 C band while leaving the 5V max_out/4=250 limit intact. */
#define CONTROL_I_MAX_OUT 512

static int32_t g_kp = CONTROL_KP;
static int32_t g_ki = CONTROL_KI;
static int32_t g_kd = CONTROL_KD;

static int32_t div_s32_trunc(int32_t num, uint32_t den)
{
    if (num < 0) {
        return -(int32_t)((uint32_t)(-num) / den);
    }
    return (int32_t)((uint32_t)num / den);
}

void control_pid_set_gains(uint16_t kp, uint16_t ki, uint16_t kd)
{
    g_kp = (int32_t)kp;
    g_ki = (int32_t)ki;
    g_kd = (int32_t)kd;
}

void control_pid_reset(control_t *ctrl)
{
    ctrl->integral = 0;
    ctrl->temp_filt_x10 = 0;
    ctrl->prev_temp_x10 = 0;
    ctrl->last_p = 0;
    ctrl->last_i = 0;
    ctrl->last_d = 0;
    ctrl->last_out = 0;
    ctrl->last_req_out = 0;
    ctrl->initialized = 0u;
}

uint16_t control_pid_step(control_t *ctrl, int16_t setpoint_c,
                          int16_t temp_x10, uint16_t gain_max_out,
                          uint16_t out_limit, uint16_t step_ms)
{
    int32_t temp_filt;
    int32_t e10;
    int32_t dt10;
    int32_t p;
    int32_t d;
    int32_t out;
    int32_t kp_s;
    int32_t ki_s;
    int32_t kd_s;
    uint32_t dt_ms = (step_ms == 0u) ? 100u : (uint32_t)step_ms;
    uint32_t filt_shift = (dt_ms <= 150u) ? 2u : 1u;

    /* Gains are defined for out units of "0.1% of 5V full power" (1000).
       Scale them with the nominal available output (gain_max_out) so the
       loop responds in fractions of available power consistently at 5V and
       20V. out_limit may exceed gain_max_out during thermal-budget grace;
       keeping gain_max_out fixed avoids a gain/scale jump at grace exit. */
    kp_s = (int32_t)(((uint32_t)g_kp * (uint32_t)gain_max_out + 500u) / 1000u);
    ki_s = (int32_t)(((uint32_t)g_ki * (uint32_t)gain_max_out + 500u) / 1000u);
    kd_s = (int32_t)(((uint32_t)g_kd * (uint32_t)gain_max_out + 500u) / 1000u);

    if (ctrl->initialized == 0u) {
        ctrl->temp_filt_x10 = temp_x10;
        ctrl->prev_temp_x10 = temp_x10;
        ctrl->initialized = 1u;
    } else {
        int32_t diff = (int32_t)temp_x10 - ctrl->temp_filt_x10;
        /* Truncate toward zero like signed /4 or /2, without __divsi3.
           At 250ms period use alpha=1/2 to keep the same physical time
           constant as alpha=1/4 at 100ms. */
        if (diff >= 0) {
            ctrl->temp_filt_x10 += diff >> filt_shift;
        } else {
            ctrl->temp_filt_x10 -= (-diff) >> filt_shift;
        }
    }

    temp_filt = ctrl->temp_filt_x10;
    e10 = (int32_t)setpoint_c * 10 - temp_filt;
    dt10 = temp_filt - ctrl->prev_temp_x10;
    ctrl->prev_temp_x10 = temp_filt;

    p = div_s32_trunc(kp_s * e10, 10u);
    d = -div_s32_trunc(kd_s * dt10 * 10, dt_ms);

    if ((e10 > CONTROL_NEAR_E10) || (e10 < -CONTROL_NEAR_E10)) {
        ctrl->integral = 0;
        out = p + d;
    } else {
        int32_t delta = div_s32_trunc(ki_s * e10 * (int32_t)dt_ms, 100000u);
        int32_t i_limit = (int32_t)((uint32_t)gain_max_out / (uint32_t)CONTROL_I_DIV);
        int32_t next;

        if (i_limit > CONTROL_I_MAX_OUT) {
            i_limit = CONTROL_I_MAX_OUT;
        }
        if (i_limit < 1) {
            i_limit = 1;
        }
        next = ctrl->integral + delta;
        if (next < 0) {
            next = 0;
        } else if (next > i_limit) {
            next = i_limit;
        }
        if ((e10 > 0) && ((p + ctrl->integral) >= (int32_t)out_limit)) {
            next = ctrl->integral;
        }
        ctrl->integral = next;
        out = p + d + ctrl->integral;
    }

    ctrl->last_req_out = out;
    if (out < 0) {
        out = 0;
    } else if (out > (int32_t)out_limit) {
        out = (int32_t)out_limit;
    }

    ctrl->last_p = p;
    ctrl->last_i = ctrl->integral;
    ctrl->last_d = d;
    ctrl->last_out = out;
    return (uint16_t)out;
}
