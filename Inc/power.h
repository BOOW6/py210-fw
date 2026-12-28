#ifndef C210_POWER_H
#define C210_POWER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Heater path / control-domain power calculations. */
uint16_t power_r_total_milliohm(int16_t tip_c);
uint16_t power_thermal_duty_cap(uint16_t vbus_mv, int16_t tip_c);
uint16_t power_watt_duty_cap(uint16_t vbus_mv, int16_t tip_c, uint8_t limit_w);
uint16_t power_duty_cap(uint16_t vbus_mv, int16_t tip_c, uint8_t limit_w);
uint16_t power_max_out(uint16_t vbus_mv, uint16_t duty_cap);
uint16_t power_duty_q4(uint16_t out, uint16_t vbus_mv, uint16_t duty_cap);
void power_avg_reset(void);
void power_avg_push(uint16_t duty_q4, uint16_t vbus_mv, int16_t tip_c);
uint16_t power_avg_duty_q4(void);
uint16_t power_estimate_x10(void);

#ifdef __cplusplus
}
#endif

#endif /* C210_POWER_H */
