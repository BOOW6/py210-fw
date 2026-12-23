#ifndef C210_BOARD_H
#define C210_BOARD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void board_init(void);
uint32_t board_uptime_ms(void);
void board_delay_ms(uint32_t ms);
void board_delay_us(uint32_t us);
void board_tick_inc(void);
void board_watchdog_init(void);
void board_watchdog_feed(void);

#ifdef __cplusplus
}
#endif

#endif /* C210_BOARD_H */
