#ifndef C210_DISPLAY_H
#define C210_DISPLAY_H

#include <stdint.h>
#include "u8g2.h"

#ifdef __cplusplus
extern "C" {
#endif

int display_init(void);
void display_clear(void);
void display_draw_text(int x, int y, const char *text);
void display_draw_text_x3(int x, int y, const char *text);
void display_draw_ui_text(int x, int y, const char *text);
int16_t display_ui_text_width(const char *text);
int display_flush(void);
uint8_t display_is_ok(void);
u8g2_t *display_get_u8g2(void);
void display_set_orientation(uint8_t left_hand);
void display_set_contrast(uint8_t level);

#ifdef __cplusplus
}
#endif

#endif /* C210_DISPLAY_H */
