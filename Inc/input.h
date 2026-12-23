#ifndef C210_INPUT_H
#define C210_INPUT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t left;
    uint8_t mid;
    uint8_t right;
    uint8_t u10_level;
    uint32_t u10_low_events;
} input_state_t;

void input_init(void);
void input_poll(input_state_t *state);
void input_set_swap_left_right(uint8_t swap);

#ifdef __cplusplus
}
#endif

#endif /* C210_INPUT_H */
