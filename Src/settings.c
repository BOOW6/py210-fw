#include "settings.h"

#include <string.h>

#include "py32f0xx.h"
#include "py32f0xx_ll_flash.h"
#include "py32f0xx_ll_system.h"

#define SETTINGS_FLASH_ADDR 0x08007F80u
#define SETTINGS_MAGIC      0x43323130u /* "C210" */
#define SETTINGS_VERSION    1u

typedef struct {
    uint32_t magic;
    uint16_t version;
    int16_t setpoint_c;
    int16_t temp_offset_c;
    int16_t temp_gain_permille;
    uint32_t reserved[28];
    uint16_t crc16;
    uint16_t pad;
} settings_record_t;

_Static_assert(sizeof(settings_record_t) == 128u, "settings record must fill one flash page");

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

static int values_valid(const settings_values_t *v)
{
    return (v->setpoint_c >= SETTINGS_MIN_SETPOINT_C) &&
           (v->setpoint_c <= SETTINGS_MAX_SETPOINT_C) &&
           (v->temp_offset_c >= SETTINGS_MIN_OFFSET_C) &&
           (v->temp_offset_c <= SETTINGS_MAX_OFFSET_C) &&
           (v->temp_gain_permille >= SETTINGS_MIN_GAIN_PERMILLE) &&
           (v->temp_gain_permille <= SETTINGS_MAX_GAIN_PERMILLE);
}

static void load_defaults(settings_values_t *out)
{
    out->setpoint_c = SETTINGS_DEFAULT_SETPOINT_C;
    out->temp_offset_c = SETTINGS_DEFAULT_OFFSET_C;
    out->temp_gain_permille = SETTINGS_DEFAULT_GAIN_PERMILLE;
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
    for (i = 0u; i < 28u; i++) {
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

    if ((flash->magic != SETTINGS_MAGIC) ||
        (flash->version != SETTINGS_VERSION)) {
        load_defaults(out);
        return;
    }
    crc = crc16_ccitt((const uint8_t *)flash,
                      (uint32_t)(sizeof(settings_record_t) - 4u));
    if (crc != flash->crc16) {
        load_defaults(out);
        return;
    }
    tmp.setpoint_c = flash->setpoint_c;
    tmp.temp_offset_c = flash->temp_offset_c;
    tmp.temp_gain_permille = flash->temp_gain_permille;
    if (values_valid(&tmp) == 0) {
        load_defaults(out);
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
