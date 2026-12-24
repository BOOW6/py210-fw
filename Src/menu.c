#include "menu.h"

#include "ui_strings.h"

#define MENU_NONE          0u
#define MENU_IDX_OFFSET    0u
#define MENU_IDX_GAIN      1u
#define MENU_IDX_SLEEP     2u
#define MENU_IDX_STBY      3u
#define MENU_IDX_ROT       4u
#define MENU_IDX_LANG      5u
#define MENU_IDX_PID_KP    6u
#define MENU_IDX_PID_KI    7u
#define MENU_IDX_PID_KD    8u
#define MENU_IDX_POWER     9u
#define MENU_IDX_RESET     10u
#define MENU_IDX_APPLY     11u
#define MENU_TIMEOUT_MS    60000u

static uint8_t g_menu_mode;       /* 0 = closed, otherwise current index + 1 */
static settings_values_t g_edit;
static uint8_t g_apply_yes;
static uint8_t g_reset_yes;
static uint8_t g_active_lang;
static uint32_t g_menu_key_ms;

static const uint16_t k_sleep_options[] = {30u, 60u, 120u, 300u};
static const uint16_t k_standby_options[] = {100u, 150u, 200u};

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

static uint8_t sleep_option_index(uint16_t value)
{
    uint8_t i;

    for (i = 0u; i < 4u; i++) {
        if (k_sleep_options[i] == value) {
            return i;
        }
    }
    return 1u;
}

static uint8_t standby_option_index(int16_t value)
{
    uint8_t i;

    for (i = 0u; i < 3u; i++) {
        if (k_standby_options[i] == (uint16_t)value) {
            return i;
        }
    }
    return 1u;
}

void menu_enter(const settings_values_t *active_cfg, uint32_t now)
{
    g_edit = *active_cfg;
    g_active_lang = (uint8_t)((active_cfg->language != 0u) ? 1u : 0u);
    g_apply_yes = 1u;
    g_reset_yes = 0u;
    g_menu_mode = (uint8_t)(MENU_IDX_OFFSET + 1u);
    g_menu_key_ms = now;
}

uint8_t menu_is_open(void)
{
    return (uint8_t)((g_menu_mode != MENU_NONE) ? 1u : 0u);
}

uint8_t menu_mode(void)
{
    return g_menu_mode;
}

uint8_t menu_index(void)
{
    return (uint8_t)((g_menu_mode != MENU_NONE) ? (uint8_t)(g_menu_mode - 1u) : 0u);
}

const settings_values_t *menu_edit(void)
{
    return &g_edit;
}

uint8_t menu_adjust_is_repeatable(void)
{
    uint8_t idx;

    if (g_menu_mode == MENU_NONE) {
        return 0u;
    }
    idx = (uint8_t)(g_menu_mode - 1u);
    return (uint8_t)((idx == MENU_IDX_OFFSET) || (idx == MENU_IDX_GAIN) ||
                     (idx == MENU_IDX_POWER) || (idx == MENU_IDX_PID_KP) ||
                     (idx == MENU_IDX_PID_KI) || (idx == MENU_IDX_PID_KD));
}

void menu_adjust(uint8_t dir, uint32_t now)
{
    uint8_t left = (dir == 1u) ? 1u : 0u;
    uint8_t right = (dir == 2u) ? 1u : 0u;
    uint8_t idx;

    if (g_menu_mode == MENU_NONE) {
        return;
    }
    g_menu_key_ms = now;
    idx = (uint8_t)(g_menu_mode - 1u);

    if (idx == MENU_IDX_OFFSET) {
        if ((left != 0u) && (g_edit.temp_offset_c > SETTINGS_MIN_OFFSET_C)) {
            g_edit.temp_offset_c--;
        }
        if ((right != 0u) && (g_edit.temp_offset_c < SETTINGS_MAX_OFFSET_C)) {
            g_edit.temp_offset_c++;
        }
    } else if (idx == MENU_IDX_GAIN) {
        if ((left != 0u) && (g_edit.temp_gain_permille > SETTINGS_MIN_GAIN_PERMILLE)) {
            g_edit.temp_gain_permille = (int16_t)(g_edit.temp_gain_permille - 10);
        }
        if ((right != 0u) && (g_edit.temp_gain_permille < SETTINGS_MAX_GAIN_PERMILLE)) {
            g_edit.temp_gain_permille = (int16_t)(g_edit.temp_gain_permille + 10);
        }
    } else if (idx == MENU_IDX_SLEEP) {
        uint8_t s = sleep_option_index(g_edit.sleep_timeout_s);
        if (left != 0u) {
            s = (uint8_t)((s == 0u) ? 3u : (s - 1u));
        } else {
            s = (uint8_t)((s == 3u) ? 0u : (s + 1u));
        }
        g_edit.sleep_timeout_s = k_sleep_options[s];
    } else if (idx == MENU_IDX_STBY) {
        uint8_t s = standby_option_index(g_edit.standby_temp_c);
        if (left != 0u) {
            s = (uint8_t)((s == 0u) ? 2u : (s - 1u));
        } else {
            s = (uint8_t)((s == 2u) ? 0u : (s + 1u));
        }
        g_edit.standby_temp_c = (int16_t)k_standby_options[s];
    } else if (idx == MENU_IDX_ROT) {
        g_edit.display_flip = (left != 0u) ? 0u : 1u;
    } else if (idx == MENU_IDX_LANG) {
        g_edit.language = (right != 0u) ? 1u : 0u;
    } else if (idx == MENU_IDX_PID_KP) {
        if ((left != 0u) && (g_edit.pid_kp > SETTINGS_MIN_PID_KP)) {
            g_edit.pid_kp--;
        }
        if ((right != 0u) && (g_edit.pid_kp < SETTINGS_MAX_PID_KP)) {
            g_edit.pid_kp++;
        }
    } else if (idx == MENU_IDX_PID_KI) {
        if ((left != 0u) && ((int32_t)g_edit.pid_ki - 5 >= SETTINGS_MIN_PID_KI)) {
            g_edit.pid_ki = (uint16_t)(g_edit.pid_ki - 5u);
        }
        if ((right != 0u) && ((int32_t)g_edit.pid_ki + 5 <= SETTINGS_MAX_PID_KI)) {
            g_edit.pid_ki = (uint16_t)(g_edit.pid_ki + 5u);
        }
    } else if (idx == MENU_IDX_PID_KD) {
        if ((left != 0u) && ((int32_t)g_edit.pid_kd - 5 >= SETTINGS_MIN_PID_KD)) {
            g_edit.pid_kd = (uint16_t)(g_edit.pid_kd - 5u);
        }
        if ((right != 0u) && ((int32_t)g_edit.pid_kd + 5 <= SETTINGS_MAX_PID_KD)) {
            g_edit.pid_kd = (uint16_t)(g_edit.pid_kd + 5u);
        }
    } else if (idx == MENU_IDX_POWER) {
        if ((left != 0u) &&
            ((int32_t)g_edit.power_limit_w - 5 >= SETTINGS_MIN_POWER_LIMIT_W)) {
            g_edit.power_limit_w = (uint8_t)(g_edit.power_limit_w - 5u);
        }
        if ((right != 0u) &&
            ((int32_t)g_edit.power_limit_w + 5 <= SETTINGS_MAX_POWER_LIMIT_W)) {
            g_edit.power_limit_w = (uint8_t)(g_edit.power_limit_w + 5u);
        }
    } else if (idx == MENU_IDX_RESET) {
        g_reset_yes = (right != 0u) ? 1u : 0u;
    } else if (idx == MENU_IDX_APPLY) {
        g_apply_yes = (right != 0u) ? 1u : 0u;
    }
}

menu_event_t menu_short_press(uint32_t now)
{
    uint8_t idx;

    if (g_menu_mode == MENU_NONE) {
        return MENU_EVT_NONE;
    }
    g_menu_key_ms = now;
    idx = (uint8_t)(g_menu_mode - 1u);

    if (idx == MENU_IDX_APPLY) {
        uint8_t apply = g_apply_yes;
        g_menu_mode = MENU_NONE;
        g_reset_yes = 0u;
        return (apply != 0u) ? MENU_EVT_APPLY : MENU_EVT_DISCARD;
    }
    if (idx == MENU_IDX_RESET) {
        if (g_reset_yes != 0u) {
            g_menu_mode = MENU_NONE;
            g_reset_yes = 0u;
            return MENU_EVT_RESET_DEFAULT;
        }
        g_reset_yes = 0u;
        g_menu_mode++;
        return MENU_EVT_ADVANCE;
    }
    g_menu_mode++;
    return MENU_EVT_ADVANCE;
}

menu_event_t menu_long_press(void)
{
    if (g_menu_mode == MENU_NONE) {
        return MENU_EVT_NONE;
    }
    g_menu_mode = MENU_NONE;
    g_reset_yes = 0u;
    return MENU_EVT_APPLY;
}

uint8_t menu_tick(uint32_t now)
{
    if ((g_menu_mode != MENU_NONE) &&
        ((uint32_t)(now - g_menu_key_ms) >= MENU_TIMEOUT_MS)) {
        g_menu_mode = MENU_NONE;
        g_reset_yes = 0u;
        return 1u;
    }
    return 0u;
}

void menu_value_text(uint8_t idx, char *out)
{
    char *v = out;
    uint8_t lang = g_active_lang;

    if (idx == MENU_IDX_OFFSET) {
        if (g_edit.temp_offset_c < 0) {
            v = append_char(v, '-');
            v = append_uint(v, (uint32_t)(-g_edit.temp_offset_c), 2, '0');
        } else {
            v = append_char(v, '+');
            v = append_uint(v, (uint32_t)g_edit.temp_offset_c, 2, '0');
        }
        v = append_char(v, 'C');
    } else if (idx == MENU_IDX_GAIN) {
        v = append_uint(v, ((uint32_t)g_edit.temp_gain_permille + 5u) / 10u, 1, ' ');
        v = append_char(v, '%');
    } else if (idx == MENU_IDX_SLEEP) {
        v = append_uint(v, (uint32_t)g_edit.sleep_timeout_s, 1, ' ');
        v = append_char(v, 'S');
    } else if (idx == MENU_IDX_STBY) {
        v = append_uint(v, (uint32_t)g_edit.standby_temp_c, 1, ' ');
        v = append_char(v, 'C');
    } else if (idx == MENU_IDX_ROT) {
        v = append_text(v, (g_edit.display_flip != 0u) ? k_ui_val_left_hand[lang]
                                                         : k_ui_val_right_hand[lang]);
    } else if (idx == MENU_IDX_LANG) {
        v = append_text(v, k_ui_lang_values[(g_edit.language != 0u) ? 1u : 0u]);
    } else if (idx == MENU_IDX_PID_KP) {
        v = append_uint(v, (uint32_t)g_edit.pid_kp, 1, ' ');
    } else if (idx == MENU_IDX_PID_KI) {
        v = append_uint(v, (uint32_t)g_edit.pid_ki, 1, ' ');
    } else if (idx == MENU_IDX_PID_KD) {
        v = append_uint(v, (uint32_t)g_edit.pid_kd, 1, ' ');
    } else if (idx == MENU_IDX_POWER) {
        v = append_uint(v, (uint32_t)g_edit.power_limit_w, 1, ' ');
        v = append_char(v, 'W');
    } else if (idx == MENU_IDX_RESET) {
        v = append_text(v, (g_reset_yes != 0u) ? k_ui_val_yes[lang] : k_ui_val_no[lang]);
    } else {
        v = append_text(v, (g_apply_yes != 0u) ? k_ui_val_yes[lang] : k_ui_val_no[lang]);
    }
    *v = '\0';
}

const char *menu_item_name(uint8_t idx, uint8_t lang)
{
    return k_ui_menu_names[(lang != 0u) ? 1u : 0u][idx];
}
