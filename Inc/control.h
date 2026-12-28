#ifndef C210_CONTROL_H
#define C210_CONTROL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t integral;
    int32_t temp_filt_x10;
    int32_t prev_temp_x10;
    int32_t last_p;
    int32_t last_i;
    int32_t last_d;
    int32_t last_out;
    int32_t last_req_out;
    uint8_t initialized;
} control_t;

void control_reset(control_t *ctrl);
void control_set_gains(uint16_t kp, uint16_t ki, uint16_t kd);
uint16_t control_step(control_t *ctrl, int16_t setpoint_c,
                      int16_t temp_x10, uint16_t gain_max_out,
                      uint16_t out_limit, uint16_t step_ms);

/* Unified backend contract: output is 0.1% of 5V full power, in [0,out_limit].
   gain_max_out is the nominal available power used for gain scaling and
   integral anti-windup; out_limit may be larger during thermal-budget grace
   without changing loop gain. */
void control_pid_reset(control_t *ctrl);
void control_pid_set_gains(uint16_t kp, uint16_t ki, uint16_t kd);
uint16_t control_pid_step(control_t *ctrl, int16_t setpoint_c,
                          int16_t temp_x10, uint16_t gain_max_out,
                          uint16_t out_limit, uint16_t step_ms);

#ifdef __cplusplus
}
#endif

#endif /* C210_CONTROL_H */
