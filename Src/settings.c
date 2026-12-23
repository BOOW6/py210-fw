#include "settings.h"

#include <stddef.h>
#include <string.h>

#include "py32f0xx.h"
#include "py32f0xx_ll_flash.h"
#include "py32f0xx_ll_system.h"

#define SETTINGS_FLASH_ADDR 0x08007F80u
#define SETTINGS_MAGIC      0x43323130u /* "C210" */
#define SETTINGS_VERSION    4u
#define SETTINGS_VERSION_V3 3u
#define SETTINGS_VERSION_V2 2u
#define SETTINGS_VERSION_V1 1u

typedef struct {
    uint32_t magic;
    uint16_t version;
    int16_t setpoint_c;
    int16_t temp_offset_c;
    int16_t temp_gain_permille;
    uint16_t sleep_timeout_s;
    uint8_t display_flip;
    uint8_t power_limit_w;
    int16_t standby_temp_c;
    uint8_t language;
    uint8_t reserved0;
    uint16_t pid_kp;
    uint16_t pid_ki;
    uint16_t pid_kd;
    uint16_t reserved1;
    uint32_t reserved[24];
    uint16_t crc16;
    uint16_t pad;
} settings_record_t;

_Static_assert(sizeof(settings_record_t) == 128u, "settings record must fill one flash page");
_Static_assert(offsetof(settings_record_t, crc16) == 124u,
               "crc16 offset must match legacy layouts");

static settings_record_t g_record __attribute__((aligned(4)));

static uint16_t crc16_ccitt(const uint8_t *data, uint32_t len)
{
    uint16_t crc = 0xFFFFu;
    uint32_t i;
    uint8_t bit;

    for (i = 0u; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (bit = 0u; bit < 8u; bit++) {
            if ((crc & 0x8000u) != 0u) {
                crc = (uint16_t)((crc << 1) ^ 0x1021u);
            } else {
                crc = (uint16_t)(crc << 1);
            }
        }
    }
    return crc;
}

static int base_values_valid(const settings_values_t *v)
{
    return (v->setpoint_c >= SETTINGS_MIN_SETPOINT_C) &&
           (v->setpoint_c <= SETTINGS_MAX_SETPOINT_C) &&
           (v->temp_offset_c >= SETTINGS_MIN_OFFSET_C) &&
           (v->temp_offset_c <= SETTINGS_MAX_OFFSET_C) &&
           (v->temp_gain_permille >= SETTINGS_MIN_GAIN_PERMILLE) &&
           (v->temp_gain_permille <= SETTINGS_MAX_GAIN_PERMILLE);
}

static int v2_values_valid(const settings_values_t *v)
{
    if (base_values_valid(v) == 0) {
        return 0;
    }
    if ((v->sleep_timeout_s < SETTINGS_MIN_SLEEP_TIMEOUT_S) ||
        (v->sleep_timeout_s > SETTINGS_MAX_SLEEP_TIMEOUT_S)) {
        return 0;
    }
    if (v->display_flip > 1u) {
        return 0;
    }
    return 1;
}

static int v3_values_valid(const settings_values_t *v)
{
    if (v2_values_valid(v) == 0) {
        return 0;
    }
    if ((v->power_limit_w < SETTINGS_MIN_POWER_LIMIT_W) ||
        (v->power_limit_w > SETTINGS_MAX_POWER_LIMIT_W)) {
        return 0;
    }
    if ((v->standby_temp_c < SETTINGS_MIN_STANDBY_TEMP_C) ||
        (v->standby_temp_c > SETTINGS_MAX_STANDBY_TEMP_C)) {
        return 0;
    }
    return 1;
}

static int values_valid(const settings_values_t *v)
{
    if (v3_values_valid(v) == 0) {
        return 0;
    }
    if (v->language > 1u) {
        return 0;
    }
    if ((v->pid_kp < SETTINGS_MIN_PID_KP) || (v->pid_kp > SETTINGS_MAX_PID_KP)) {
        return 0;
    }
    if ((v->pid_ki > SETTINGS_MAX_PID_KI) || (v->pid_kd > SETTINGS_MAX_PID_KD)) {
        return 0;
    }
    return 1;
}

static void apply_v4_defaults(settings_values_t *v)
{
    v->language = SETTINGS_DEFAULT_LANGUAGE;
    v->pid_kp = SETTINGS_DEFAULT_PID_KP;
    v->pid_ki = SETTINGS_DEFAULT_PID_KI;
    v->pid_kd = SETTINGS_DEFAULT_PID_KD;
}

void settings_defaults(settings_values_t *out)
{
    out->setpoint_c = SETTINGS_DEFAULT_SETPOINT_C;
    out->temp_offset_c = SETTINGS_DEFAULT_OFFSET_C;
    out->temp_gain_permille = SETTINGS_DEFAULT_GAIN_PERMILLE;
    out->sleep_timeout_s = SETTINGS_DEFAULT_SLEEP_TIMEOUT_S;
    out->display_flip = SETTINGS_DEFAULT_DISPLAY_FLIP;
    out->power_limit_w = SETTINGS_DEFAULT_POWER_LIMIT_W;
    out->standby_temp_c = SETTINGS_DEFAULT_STANDBY_TEMP_C;
    apply_v4_defaults(out);
}

static void fill_record(const settings_values_t *in)
{
    uint32_t i;

    memset(&g_record, 0, sizeof(g_record));
    g_record.magic = SETTINGS_MAGIC;
    g_record.version = SETTINGS_VERSION;
    g_record.setpoint_c = in->setpoint_c;
    g_record.temp_offset_c = in->temp_offset_c;
    g_record.temp_gain_permille = in->temp_gain_permille;
    g_record.sleep_timeout_s = in->sleep_timeout_s;
    g_record.display_flip = in->display_flip;
    g_record.power_limit_w = in->power_limit_w;
    g_record.standby_temp_c = in->standby_temp_c;
    g_record.language = in->language;
    g_record.pid_kp = in->pid_kp;
    g_record.pid_ki = in->pid_ki;
    g_record.pid_kd = in->pid_kd;
    for (i = 0u; i < 24u; i++) {
        g_record.reserved[i] = 0u;
    }
    g_record.crc16 = crc16_ccitt((const uint8_t *)&g_record,
                                 (uint32_t)(sizeof(settings_record_t) - 4u));
}

void settings_load(settings_values_t *out)
{
    const settings_record_t *flash = (const settings_record_t *)SETTINGS_FLASH_ADDR;
    uint16_t crc;
    settings_values_t tmp;

    if (flash->magic != SETTINGS_MAGIC) {
        settings_defaults(out);
        return;
    }

    crc = crc16_ccitt((const uint8_t *)flash,
                      (uint32_t)(sizeof(settings_record_t) - 4u));
    if (crc != flash->crc16) {
        settings_defaults(out);
        return;
    }

    tmp.setpoint_c = flash->setpoint_c;
    tmp.temp_offset_c = flash->temp_offset_c;
    tmp.temp_gain_permille = flash->temp_gain_permille;

    if (flash->version == SETTINGS_VERSION) {
        tmp.sleep_timeout_s = flash->sleep_timeout_s;
        tmp.display_flip = flash->display_flip;
        tmp.power_limit_w = flash->power_limit_w;
        tmp.standby_temp_c = flash->standby_temp_c;
        tmp.language = flash->language;
        tmp.pid_kp = flash->pid_kp;
        tmp.pid_ki = flash->pid_ki;
        tmp.pid_kd = flash->pid_kd;
        if (values_valid(&tmp) == 0) {
            settings_defaults(out);
            return;
        }
    } else if (flash->version == SETTINGS_VERSION_V3) {
        tmp.sleep_timeout_s = flash->sleep_timeout_s;
        tmp.display_flip = flash->display_flip;
        tmp.power_limit_w = flash->power_limit_w;
        tmp.standby_temp_c = flash->standby_temp_c;
        if (v3_values_valid(&tmp) == 0) {
            settings_defaults(out);
            return;
        }
        apply_v4_defaults(&tmp);
    } else if (flash->version == SETTINGS_VERSION_V2) {
        tmp.sleep_timeout_s = flash->sleep_timeout_s;
        tmp.display_flip = flash->display_flip;
        if (v2_values_valid(&tmp) == 0) {
            settings_defaults(out);
            return;
        }
        tmp.power_limit_w = SETTINGS_DEFAULT_POWER_LIMIT_W;
        tmp.standby_temp_c = SETTINGS_DEFAULT_STANDBY_TEMP_C;
        apply_v4_defaults(&tmp);
    } else if (flash->version == SETTINGS_VERSION_V1) {
        if (base_values_valid(&tmp) == 0) {
            settings_defaults(out);
            return;
        }
        tmp.sleep_timeout_s = SETTINGS_DEFAULT_SLEEP_TIMEOUT_S;
        tmp.display_flip = SETTINGS_DEFAULT_DISPLAY_FLIP;
        tmp.power_limit_w = SETTINGS_DEFAULT_POWER_LIMIT_W;
        tmp.standby_temp_c = SETTINGS_DEFAULT_STANDBY_TEMP_C;
        apply_v4_defaults(&tmp);
    } else {
        settings_defaults(out);
        return;
    }

    *out = tmp;
}

int settings_save(const settings_values_t *in)
{
    uint32_t primask;
    int ok = 0;

    if (values_valid(in) == 0) {
        return 0;
    }
    fill_record(in);

    primask = __get_PRIMASK();
    __disable_irq();

    LL_FLASH_SetLatency(LL_FLASH_LATENCY_0);
    LL_FLASH_Unlock(FLASH);
    LL_FLASH_TIMMING_SEQUENCE_CONFIG_24M();

    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_EnablePageErase(FLASH);
    LL_FLASH_SetEraseAddress(FLASH, SETTINGS_FLASH_ADDR);
    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_DisablePageErase(FLASH);

    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_EnablePageProgram(FLASH);
    LL_FLASH_PageProgram(FLASH, SETTINGS_FLASH_ADDR, (uint32_t *)&g_record);
    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_DisablePageProgram(FLASH);
    LL_FLASH_Lock(FLASH);

    __set_PRIMASK(primask);

    if (memcmp((const void *)SETTINGS_FLASH_ADDR, &g_record,
               sizeof(settings_record_t)) == 0) {
        ok = 1;
    }
    return ok;
}
