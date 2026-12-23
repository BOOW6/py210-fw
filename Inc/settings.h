#ifndef C210_SETTINGS_H
#define C210_SETTINGS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_DEFAULT_SETPOINT_C   200
#define SETTINGS_MIN_SETPOINT_C       50
#define SETTINGS_MAX_SETPOINT_C       400
#define SETTINGS_DEFAULT_OFFSET_C     0
#define SETTINGS_MIN_OFFSET_C         (-50)
#define SETTINGS_MAX_OFFSET_C         50
#define SETTINGS_DEFAULT_GAIN_PERMILLE 1000
#define SETTINGS_MIN_GAIN_PERMILLE    800
#define SETTINGS_MAX_GAIN_PERMILLE    1200
#define SETTINGS_DEFAULT_SLEEP_TIMEOUT_S 60
#define SETTINGS_MIN_SLEEP_TIMEOUT_S  30
#define SETTINGS_MAX_SLEEP_TIMEOUT_S  300
#define SETTINGS_DEFAULT_DISPLAY_FLIP 0
#define SETTINGS_DEFAULT_POWER_LIMIT_W 60
#define SETTINGS_MIN_POWER_LIMIT_W    5
#define SETTINGS_MAX_POWER_LIMIT_W    60
#define SETTINGS_DEFAULT_STANDBY_TEMP_C 150
#define SETTINGS_MIN_STANDBY_TEMP_C   100
#define SETTINGS_MAX_STANDBY_TEMP_C   200

typedef struct {
    int16_t setpoint_c;
    int16_t temp_offset_c;
    int16_t temp_gain_permille;
    uint16_t sleep_timeout_s;
    uint8_t display_flip;
    uint8_t power_limit_w;
    int16_t standby_temp_c;
} settings_values_t;

void settings_load(settings_values_t *out);
int settings_save(const settings_values_t *in);
void settings_defaults(settings_values_t *out);

#ifdef __cplusplus
}
#endif

#endif /* C210_SETTINGS_H */
