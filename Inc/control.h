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
    uint8_t initialized;
} control_t;

void control_reset(control_t *ctrl);
void control_set_gains(uint16_t kp, uint16_t ki, uint16_t kd);
uint16_t control_step(control_t *ctrl, int16_t setpoint_c,
                      int16_t temp_x10, uint16_t max_out);

#ifdef __cplusplus
}
#endif

#endif /* C210_CONTROL_H */
