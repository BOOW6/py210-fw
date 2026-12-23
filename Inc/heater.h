#ifndef C210_HEATER_H
#define C210_HEATER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HEATER_PWM_PERIOD   1200u
#define HEATER_PWM_FREQ_HZ  20000u
#define HEATER_BLANKING_MIN_US  2000u
#define HEATER_BLANKING_MAX_US  20000u
#define HEATER_BLANKING_MIN_MV  5000u
#define HEATER_BLANKING_MAX_MV  20000u

void heater_init(void);
void heater_set_duty(uint16_t duty);
void heater_disable(void);
void heater_suspend_for_sample(void);
void heater_resume_after_sample(void);
uint16_t heater_get_duty(void);
uint8_t heater_is_enabled(void);

#ifdef __cplusplus
}
#endif

#endif /* C210_HEATER_H */
