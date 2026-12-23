#ifndef C210_DISPLAY_H
#define C210_DISPLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int display_init(void);
void display_clear(void);
void display_draw_text(int x, int y, const char *text);
int display_flush(void);
uint8_t display_is_ok(void);

#ifdef __cplusplus
}
#endif

#endif /* C210_DISPLAY_H */
