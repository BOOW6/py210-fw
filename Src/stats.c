#include "stats.h"

#include <stddef.h>
#include <string.h>

#include "py32f0xx.h"
#include "py32f0xx_ll_flash.h"
#include "py32f0xx_ll_rcc.h"
#include "py32f0xx_ll_system.h"

#define STATS_PAGE_A        0x08007E80u
#define STATS_PAGE_B        0x08007F00u
#define STATS_MAGIC         0x43323153u /* "C21S" stored little-endian */
#define STATS_VERSION       1u
#define STATS_FAULT_SLOTS   8u

#define RESET_FLAG_IWDG     0x0001u
#define RESET_FLAG_PIN      0x0002u
#define RESET_FLAG_SOFT     0x0004u
#define RESET_FLAG_POWER    0x0008u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t reset_flags;
    uint32_t seq;
    uint32_t total_heat_s;
    uint32_t boot_count;
    uint16_t iwdg_reset_count;
    uint16_t fault_counts[STATS_FAULT_SLOTS];
    uint16_t reserved0;
    uint32_t reserved[21];
    uint16_t crc16;
    uint16_t pad;
} stats_record_t;

_Static_assert(sizeof(stats_record_t) == 128u, "stats record must fill one flash page");
_Static_assert(offsetof(stats_record_t, crc16) == 124u, "unexpected crc offset");

volatile uint32_t g_stat_total_heat_s;
volatile uint16_t g_stat_fault_counts[FAULT_CODE_COUNT];
volatile uint32_t g_stat_boot_count;
volatile uint16_t g_stat_iwdg_resets;
volatile uint16_t g_stat_last_reset_flags;

static stats_record_t g_record __attribute__((aligned(4)));
static uint32_t g_seq;
static uint32_t g_heat_ms_acc;
static uint8_t g_last_page; /* 0 = A, 1 = B */
static uint8_t g_dirty;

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

static uint32_t sat_add_u32(uint32_t a, uint32_t b)
{
    if (a >= (0xFFFFFFFFu - b)) {
        return 0xFFFFFFFFu;
    }
    return a + b;
}

static uint16_t sat_inc_u16(uint16_t a)
{
    return (a == 0xFFFFu) ? 0xFFFFu : (uint16_t)(a + 1u);
}

static int record_valid(const stats_record_t *r)
{
    uint16_t crc;

    if ((r->magic != STATS_MAGIC) || (r->version != STATS_VERSION)) {
        return 0;
    }
    crc = crc16_ccitt((const uint8_t *)r, (uint32_t)(sizeof(stats_record_t) - 4u));
    return (crc == r->crc16) ? 1 : 0;
}

static void load_record(const stats_record_t *r)
{
    uint8_t i;

    g_seq = r->seq;
    g_stat_total_heat_s = r->total_heat_s;
    g_stat_boot_count = r->boot_count;
    g_stat_iwdg_resets = r->iwdg_reset_count;
    g_stat_last_reset_flags = r->reset_flags;
    for (i = 0u; i < FAULT_CODE_COUNT; i++) {
        g_stat_fault_counts[i] = r->fault_counts[i];
    }
    g_dirty = 0u;
}

static int flash_write_page(uint32_t addr)
{
    uint32_t primask;
    int ok = 0;

    primask = __get_PRIMASK();
    __disable_irq();

    LL_FLASH_SetLatency(LL_FLASH_LATENCY_0);
    LL_FLASH_Unlock(FLASH);
    LL_FLASH_TIMMING_SEQUENCE_CONFIG_24M();

    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_EnablePageErase(FLASH);
    LL_FLASH_SetEraseAddress(FLASH, addr);
    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_DisablePageErase(FLASH);

    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_EnablePageProgram(FLASH);
    LL_FLASH_PageProgram(FLASH, addr, (uint32_t *)&g_record);
    while (LL_FLASH_IsActiveFlag_BUSY(FLASH) != 0u) {
    }
    LL_FLASH_DisablePageProgram(FLASH);
    LL_FLASH_Lock(FLASH);

    __set_PRIMASK(primask);

    if (memcmp((const void *)addr, &g_record, sizeof(stats_record_t)) == 0) {
        ok = 1;
    }
    return ok;
}

void stats_init(void)
{
    const stats_record_t *page_a = (const stats_record_t *)STATS_PAGE_A;
    const stats_record_t *page_b = (const stats_record_t *)STATS_PAGE_B;
    int valid_a = record_valid(page_a);
    int valid_b = record_valid(page_b);
    uint16_t flags = 0u;
    uint8_t i;

    if ((valid_a != 0) && (valid_b != 0)) {
        if ((int32_t)(page_a->seq - page_b->seq) > 0) {
            load_record(page_a);
            g_last_page = 0u;
        } else {
            load_record(page_b);
            g_last_page = 1u;
        }
    } else if (valid_a != 0) {
        load_record(page_a);
        g_last_page = 0u;
    } else if (valid_b != 0) {
        load_record(page_b);
        g_last_page = 1u;
    } else {
        g_seq = 0u;
        g_stat_total_heat_s = 0u;
        g_stat_boot_count = 0u;
        g_stat_iwdg_resets = 0u;
        g_stat_last_reset_flags = 0u;
        for (i = 0u; i < FAULT_CODE_COUNT; i++) {
            g_stat_fault_counts[i] = 0u;
        }
        g_last_page = 1u; /* first write goes to page A */
    }

#if defined(LL_RCC_CSR_IWDGRSTF)
    if (LL_RCC_IsActiveFlag_IWDGRST() != 0u) {
        flags |= RESET_FLAG_IWDG;
    }
#endif
#if defined(LL_RCC_CSR_PINRSTF)
    if (LL_RCC_IsActiveFlag_PINRST() != 0u) {
        flags |= RESET_FLAG_PIN;
    }
#endif
#if defined(LL_RCC_CSR_SFTRSTF)
    if (LL_RCC_IsActiveFlag_SFTRST() != 0u) {
        flags |= RESET_FLAG_SOFT;
    }
#endif
#if defined(LL_RCC_CSR_PWRRSTF)
    if (LL_RCC_IsActiveFlag_PWRRST() != 0u) {
        flags |= RESET_FLAG_POWER;
    }
#endif
    LL_RCC_ClearResetFlags();

    g_stat_boot_count = sat_add_u32(g_stat_boot_count, 1u);
    g_stat_last_reset_flags = flags;
    if ((flags & RESET_FLAG_IWDG) != 0u) {
        g_stat_iwdg_resets = sat_inc_u16(g_stat_iwdg_resets);
    }
    g_dirty = 1u;
    stats_flush();
}

void stats_add_heat_ms(uint32_t ms)
{
    g_heat_ms_acc += ms;
    while (g_heat_ms_acc >= 1000u) {
        g_heat_ms_acc -= 1000u;
        g_stat_total_heat_s = sat_add_u32(g_stat_total_heat_s, 1u);
        g_dirty = 1u;
    }
}

void stats_add_fault(uint8_t fault_code)
{
    uint8_t idx;

    if ((fault_code == FAULT_NONE) || (fault_code > FAULT_CODE_COUNT)) {
        return;
    }
    idx = (uint8_t)(fault_code - 1u);
    g_stat_fault_counts[idx] = sat_inc_u16(g_stat_fault_counts[idx]);
    g_dirty = 1u;
}

void stats_flush(void)
{
    uint8_t i;
    uint32_t target;

    if (g_dirty == 0u) {
        return;
    }

    g_seq++;
    memset(&g_record, 0, sizeof(g_record));
    g_record.magic = STATS_MAGIC;
    g_record.version = STATS_VERSION;
    g_record.reset_flags = g_stat_last_reset_flags;
    g_record.seq = g_seq;
    g_record.total_heat_s = g_stat_total_heat_s;
    g_record.boot_count = g_stat_boot_count;
    g_record.iwdg_reset_count = g_stat_iwdg_resets;
    for (i = 0u; i < FAULT_CODE_COUNT; i++) {
        g_record.fault_counts[i] = g_stat_fault_counts[i];
    }
    g_record.crc16 = crc16_ccitt((const uint8_t *)&g_record,
                                 (uint32_t)(sizeof(stats_record_t) - 4u));

    target = (g_last_page == 0u) ? STATS_PAGE_B : STATS_PAGE_A;
    if (flash_write_page(target) != 0) {
        g_last_page = (uint8_t)((g_last_page == 0u) ? 1u : 0u);
        g_dirty = 0u;
    }
}
