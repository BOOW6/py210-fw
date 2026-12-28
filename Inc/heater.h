#ifndef C210_HEATER_H
#define C210_HEATER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HEATER_PWM_PERIOD   1200u
#define HEATER_TICK_US      4u      /* TIM16 burst timer tick */
#define HEATER_PERIOD_US    200000u /* 200 ms low-power control period */
#define HEATER_PERIOD_TICKS (HEATER_PERIOD_US / HEATER_TICK_US)

void heater_init(void);
void heater_start_burst(uint16_t pwm_duty, uint32_t burst_ticks);
void heater_disable(void);
void heater_suspend_for_sample(void);
void heater_resume_after_sample(void);
uint16_t heater_get_duty(void);
uint32_t heater_get_pulse_ticks(void);
uint8_t heater_is_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* C210_HEATER_H */
