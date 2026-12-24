#include "control.h"

/* Output is in 0.1% of 5V full power (1000 = 100% at 5V). */
#define CONTROL_KP 25
#define CONTROL_KI 100
#define CONTROL_KD 50
#define CONTROL_NEAR_E10 120
#define CONTROL_I_DIV 4

static int32_t g_kp = CONTROL_KP;
static int32_t g_ki = CONTROL_KI;
static int32_t g_kd = CONTROL_KD;

void control_set_gains(uint16_t kp, uint16_t ki, uint16_t kd)
{
    g_kp = (int32_t)kp;
    g_ki = (int32_t)ki;
    g_kd = (int32_t)kd;
}

void control_reset(control_t *ctrl)
{
    ctrl->integral = 0;
    ctrl->temp_filt_x10 = 0;
    ctrl->prev_temp_x10 = 0;
    ctrl->last_p = 0;
    ctrl->last_i = 0;
    ctrl->last_d = 0;
    ctrl->last_out = 0;
    ctrl->initialized = 0u;
}

uint16_t control_step(control_t *ctrl, int16_t setpoint_c,
                      int16_t temp_x10, uint16_t max_out)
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

    /* Gains are defined for out units of "0.1% of 5V full power" (1000).
       Scale them with the currently available output (max_out) so the loop
       responds in fractions of available power consistently at 5V and 20V
       (at 5V max_out ~= 1000, leaving the original tuning unchanged). */
    kp_s = ((int32_t)g_kp * (int32_t)max_out + 500) / 1000;
    ki_s = ((int32_t)g_ki * (int32_t)max_out + 500) / 1000;
    kd_s = ((int32_t)g_kd * (int32_t)max_out + 500) / 1000;

    if (ctrl->initialized == 0u) {
        ctrl->temp_filt_x10 = temp_x10;
        ctrl->prev_temp_x10 = temp_x10;
        ctrl->initialized = 1u;
    } else {
        ctrl->temp_filt_x10 += (temp_x10 - ctrl->temp_filt_x10) / 4;
    }

    temp_filt = ctrl->temp_filt_x10;
    e10 = (int32_t)setpoint_c * 10 - temp_filt;
    dt10 = temp_filt - ctrl->prev_temp_x10;
    ctrl->prev_temp_x10 = temp_filt;

    p = (kp_s * e10) / 10;
    d = -(kd_s * dt10) / 10;

    if ((e10 > CONTROL_NEAR_E10) || (e10 < -CONTROL_NEAR_E10)) {
        ctrl->integral = 0;
        out = p + d;
    } else {
        int32_t delta = (ki_s * e10) / 1000;
        int32_t i_limit = (int32_t)(max_out / CONTROL_I_DIV);
        int32_t next;

        if (i_limit < 1) {
            i_limit = 1;
        }
        next = ctrl->integral + delta;
        if (next < 0) {
            next = 0;
        } else if (next > i_limit) {
            next = i_limit;
        }
        if ((e10 > 0) && ((p + ctrl->integral) >= (int32_t)max_out)) {
            next = ctrl->integral;
        }
        ctrl->integral = next;
        out = p + d + ctrl->integral;
    }

    if (out < 0) {
        out = 0;
    } else if (out > (int32_t)max_out) {
        out = (int32_t)max_out;
    }

    ctrl->last_p = p;
    ctrl->last_i = ctrl->integral;
    ctrl->last_d = d;
    ctrl->last_out = out;
    return (uint16_t)out;
}
