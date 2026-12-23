#ifndef C210_STATS_H
#define C210_STATS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fault reasons; also used for the big temperature-area fault codes. */
#define FAULT_NONE 0u
#define FAULT_SEN  1u
#define FAULT_OPN  2u
#define FAULT_OVP  3u
#define FAULT_LOV  4u
#define FAULT_HOT  5u
#define FAULT_TIM  6u
#define FAULT_NOH  7u
#define FAULT_STK  8u
#define FAULT_CODE_COUNT 8u

extern volatile uint32_t g_stat_total_heat_s;
extern volatile uint16_t g_stat_fault_counts[FAULT_CODE_COUNT];
extern volatile uint32_t g_stat_boot_count;
extern volatile uint16_t g_stat_iwdg_resets;
extern volatile uint16_t g_stat_last_reset_flags;

void stats_init(void);
void stats_add_heat_ms(uint32_t ms);
void stats_add_fault(uint8_t fault_code);
void stats_flush(void);

#ifdef __cplusplus
}
#endif

#endif /* C210_STATS_H */
