#ifndef C210_SETTINGS_H
#define C210_SETTINGS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SETTINGS_DEFAULT_SETPOINT_C   200
#define SETTINGS_MIN_SETPOINT_C       50
#define SETTINGS_MAX_SETPOINT_C       300
#define SETTINGS_DEFAULT_OFFSET_C     0
#define SETTINGS_MIN_OFFSET_C         (-30)
#define SETTINGS_MAX_OFFSET_C         30
#define SETTINGS_DEFAULT_GAIN_PERMILLE 1000
#define SETTINGS_MIN_GAIN_PERMILLE    800
#define SETTINGS_MAX_GAIN_PERMILLE    1200

typedef struct {
    int16_t setpoint_c;
    int16_t temp_offset_c;
    int16_t temp_gain_permille;
} settings_values_t;

void settings_load(settings_values_t *out);
int settings_save(const settings_values_t *in);

#ifdef __cplusplus
}
#endif

#endif /* C210_SETTINGS_H */
