#ifndef C210_SENSORS_H
#define C210_SENSORS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t pa3_raw;
    uint16_t vbus_raw;
    uint16_t mcu_raw;
    uint16_t vbus_mv;
    int16_t mcu_c;
    int16_t tip_c;
    int16_t tip_c_x10;
    uint8_t tip_open;
    uint8_t ok;
    uint32_t error_count;
} sensors_state_t;

void sensors_init(void);
void sensors_set_calibration(int16_t offset_c, int16_t gain_permille);
void sensors_poll(sensors_state_t *state);

#ifdef __cplusplus
}
#endif

#endif /* C210_SENSORS_H */
