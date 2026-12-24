#include "ui.h"

#include "display.h"
#include "menu.h"
#include "safety.h"

static char *append_char(char *p, char c)
{
    *p++ = c;
    return p;
}

static char *append_text(char *p, const char *text)
{
    while (*text != '\0') {
        *p++ = *text++;
    }
    return p;
}

static char *append_uint(char *p, uint32_t value, int min_width, char pad)
{
    char tmp[10];
    int n = 0;

    do {
        tmp[n++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u);
    while (n < min_width) {
        tmp[n++] = pad;
    }
    while (n > 0) {
        *p++ = tmp[--n];
    }
    return p;
}

void ui_render(const ui_view_t *view)
{
    char big[4];
    char line[8];
    char *p;

    display_clear();

    if (view->menu_open != 0u) {
        uint8_t idx = view->menu_index;
        uint8_t page_start = (uint8_t)((idx / 3u) * 3u);
        uint8_t row;
        char mval[16];

        for (row = 0u; row < 3u; row++) {
            uint8_t item = (uint8_t)(page_start + row);
            int16_t vw;
            int vx;
            int y = (int)(row * 10u);
            if (item >= MENU_ITEM_COUNT) {
                break;
            }
            menu_value_text(item, mval);
            vw = display_ui_text_width(mval);
            vx = 96 - (int)vw;
            display_draw_ui_text(0, y, (item == idx) ? ">" : " ");
            display_draw_ui_text(8, y, menu_item_name(item, view->language));
            display_draw_ui_text(vx, y, mval);
        }
        return;
    }

    if (view->fault_code != 0u) {
        const char *ft = safety_fault_text(view->fault_code);
        big[0] = ft[0];
        big[1] = ft[1];
        big[2] = ft[2];
        big[3] = '\0';
    } else if (view->tip_c < 0) {
        int32_t mag = -(int32_t)view->tip_c;
        if (mag > 99) {
            mag = 99;
        }
        p = big;
        p = append_char(p, '-');
        p = append_uint(p, (uint32_t)mag, 2, ' ');
        *p = '\0';
    } else if (view->tip_c > 999) {
        big[0] = '9';
        big[1] = '9';
        big[2] = '9';
        big[3] = '\0';
    } else {
        p = big;
        p = append_uint(p, (uint32_t)view->tip_c, 3, ' ');
        *p = '\0';
    }
    display_draw_text_x3(0, 1, big);

    p = line;
    switch (view->state) {
    case UI_STATE_ON:
        p = append_text(p, "ON ");
        break;
    case UI_STATE_BOOST:
        p = append_text(p, "BST");
        break;
    case UI_STATE_STANDBY:
        p = append_text(p, "SBY");
        break;
    case UI_STATE_SLEEP:
        p = append_text(p, "SLP");
        break;
    default:
        p = append_text(p, "OFF");
        break;
    }
    p = append_uint(p, (uint32_t)view->shown_setpoint_c, 3, ' ');
    *p = '\0';
    display_draw_text(58, 0, line);

    p = line;
    p = append_char(p, 'V');
    /* Fixed 6-char layout: "V" + 2-char integer part (space padded) + "." + 2 decimals. */
    p = append_uint(p, (uint32_t)view->vbus_mv / 1000u, 2, ' ');
    p = append_char(p, '.');
    p = append_uint(p, ((uint32_t)view->vbus_mv % 1000u) / 10u, 2, '0');
    *p = '\0';
    display_draw_text(58, 8, line);

    p = line;
    {
        /* Fixed 6-char layout like the P row: "D" at the left column and
           the percent value right-aligned (x=58+36=94). */
        uint32_t pct = ((uint32_t)view->avg_duty_q4 * 100u + 9600u) / 19200u;
        p = append_char(p, 'D');
        if (pct >= 100u) {
            p = append_text(p, " 100%");
        } else {
            p = append_text(p, "  ");
            p = append_uint(p, pct, 2, '0');
            p = append_char(p, '%');
        }
        *p = '\0';
    }
    display_draw_text(58, 16, line);

    p = line;
    p = append_char(p, 'P');
    {
        uint32_t power = view->power_x10;
        if (power > 999u) {
            power = 999u;
        }
        p = append_uint(p, power / 10u, 2, ' ');
        p = append_char(p, '.');
        p = append_char(p, (char)('0' + (power % 10u)));
    }
    p = append_char(p, 'W');
    *p = '\0';
    display_draw_text(58, 24, line);
}
