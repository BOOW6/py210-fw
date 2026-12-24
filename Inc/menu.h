#ifndef C210_MENU_H
#define C210_MENU_H

#include <stdint.h>

#include "settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MENU_ITEM_COUNT 12u

typedef enum {
    MENU_EVT_NONE = 0,
    MENU_EVT_ADVANCE,
    MENU_EVT_APPLY,
    MENU_EVT_RESET_DEFAULT,
    MENU_EVT_DISCARD
} menu_event_t;

void menu_enter(const settings_values_t *active_cfg, uint32_t now);
uint8_t menu_is_open(void);
uint8_t menu_mode(void);
uint8_t menu_index(void);
const settings_values_t *menu_edit(void);
void menu_adjust(uint8_t dir, uint32_t now);
uint8_t menu_adjust_is_repeatable(void);
menu_event_t menu_short_press(uint32_t now);
menu_event_t menu_long_press(void);
uint8_t menu_tick(uint32_t now);
void menu_value_text(uint8_t idx, char *out);
const char *menu_item_name(uint8_t idx, uint8_t lang);

#ifdef __cplusplus
}
#endif

#endif /* C210_MENU_H */
