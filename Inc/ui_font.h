#ifndef C210_UI_FONT_H
#define C210_UI_FONT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Row-major packed bitmap (MSB = leftmost pixel). ui_font_bitmap is the blob
   of all glyph bitmaps; offset is relative to its start. */
typedef struct {
    uint16_t codepoint;
    uint16_t offset;
    uint8_t advance;
    uint8_t top;
    uint8_t width;
    uint8_t height;
} ui_font_glyph_t;

extern const uint16_t ui_font_line_height;
extern const uint16_t ui_font_glyph_count;
extern const ui_font_glyph_t ui_font_glyphs[];
extern const uint8_t ui_font_bitmap[];

#ifdef __cplusplus
}
#endif

#endif /* C210_UI_FONT_H */
