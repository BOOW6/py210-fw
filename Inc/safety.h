#ifndef C210_SAFETY_H
#define C210_SAFETY_H

#include <stdint.h>

#include "sensors.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bits returned by safety_monitor_sensors(). */
#define SAFETY_TRIP_SEN 0x01u
#define SAFETY_TRIP_STK 0x02u

uint8_t safety_persistent_fault(const sensors_state_t *sensors);
uint8_t safety_active_fault(const sensors_state_t *sensors, uint32_t now);
const char *safety_fault_text(uint8_t code);
void safety_latch_fault(uint8_t code, uint32_t now);
void safety_latch_blocked(uint8_t code, uint32_t now);
void safety_clear_latch(void);
void safety_clear_faults(void);
uint8_t safety_fault_blocked(void);
uint8_t safety_can_heat(const sensors_state_t *sensors);

void safety_monitor_reset(void);
uint8_t safety_monitor_sensors(const sensors_state_t *sensors, uint32_t now,
                               uint8_t heating, uint16_t step_ms);
uint8_t safety_monitor_heating(const sensors_state_t *sensors, uint16_t out,
                               uint16_t max_out, uint16_t step_ms, uint32_t now);

#ifdef __cplusplus
}
#endif

#endif /* C210_SAFETY_H */
