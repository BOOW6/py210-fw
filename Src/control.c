#include "control.h"

void control_set_gains(uint16_t kp, uint16_t ki, uint16_t kd)
{
    control_pid_set_gains(kp, ki, kd);
}

void control_reset(control_t *ctrl)
{
    control_pid_reset(ctrl);
}

uint16_t control_step(control_t *ctrl, int16_t setpoint_c,
                      int16_t temp_x10, uint16_t gain_max_out,
                      uint16_t out_limit, uint16_t step_ms)
{
    return control_pid_step(ctrl, setpoint_c, temp_x10, gain_max_out,
                            out_limit, step_ms);
}
