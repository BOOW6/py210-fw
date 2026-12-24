#ifndef C210_UI_H
#define C210_UI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_STATE_OFF     0u
#define UI_STATE_ON      1u
#define UI_STATE_BOOST   2u
#define UI_STATE_STANDBY 3u
#define UI_STATE_SLEEP   4u

typedef struct {
    uint8_t menu_open;
    uint8_t menu_index;
    uint8_t language;
    uint8_t fault_code;
    int16_t tip_c;
    uint8_t state;
    uint16_t shown_setpoint_c;
    uint16_t vbus_mv;
    uint16_t avg_duty_q4;
    uint16_t power_x10;
} ui_view_t;

void ui_render(const ui_view_t *view);

#ifdef __cplusplus
}
#endif

#endif /* C210_UI_H */
