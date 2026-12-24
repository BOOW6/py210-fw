#include "ui_strings.h"

/* ui-generated-chars: 0123456789+-.%> CSWDVPONBTYLFEHIMK */
/* Characters above are emitted dynamically by ui.c/menu.c/safety.c (digits,
   signs, units, status/fault codes, menu marker, space). Keep this list in
   sync when adding UI text that is not a string literal in this file; the
   font subset generator reads it in addition to the string literals. */

const char * const k_ui_menu_names[2][UI_MENU_ITEM_COUNT] = {
    {
        "温度偏移",
        "温度增益",
        "休眠时间",
        "待机温度",
        "左右手",
        "语言",
        "PID比例",
        "PID积分",
        "PID微分",
        "功率限幅",
        "恢复默认",
        "应用退出"
    },
    {
        "Offset",
        "Gain",
        "Sleep",
        "Standby",
        "Rotate",
        "Language",
        "PID Kp",
        "PID Ki",
        "PID Kd",
        "Max Power",
        "Reset",
        "Apply"
    }
};

const char * const k_ui_lang_values[2] = { "中文", "EN" };
const char * const k_ui_val_right_hand[2] = { "右手", "Right" };
const char * const k_ui_val_left_hand[2] = { "左手", "Left" };
const char * const k_ui_val_yes[2] = { "是", "Yes" };
const char * const k_ui_val_no[2] = { "否", "No" };
