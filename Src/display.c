#include "display.h"

#include "board.h"
#include "py32f0xx.h"
#include "py32f0xx_ll_gpio.h"
#include "u8g2.h"
#include "ui_font.h"

#define CH1115_I2C_ADDR 0x3Cu
#define DISPLAY_WIDTH   96u
#define DISPLAY_HEIGHT  32u

static u8g2_t g_u8g2;
static uint8_t g_u8g2_buf[DISPLAY_WIDTH * DISPLAY_HEIGHT / 8u];
static uint8_t g_i2c_ok;
static uint8_t g_display_ok;
static uint8_t g_left_hand;

static uint16_t ui_next_utf8(const char **pp);
static const ui_font_glyph_t *ui_find_glyph(uint16_t cp);
static uint8_t ui_glyph_pixel(const ui_font_glyph_t *g, uint8_t row, uint8_t col);

static void delay_loop(uint32_t count)
{
    while (count--) {
        __NOP();
    }
}

static void i2c_delay(void)
{
    delay_loop(10u);
}

static void sda_release(void)
{
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_5);
}

static void sda_low(void)
{
    LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_5);
}

static void scl_release(void)
{
    LL_GPIO_SetOutputPin(GPIOA, LL_GPIO_PIN_6);
}

static void scl_low(void)
{
    LL_GPIO_ResetOutputPin(GPIOA, LL_GPIO_PIN_6);
}

static int sda_read(void)
{
    return LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_5) ? 1 : 0;
}

static void i2c_start(void)
{
    sda_release();
    scl_release();
    i2c_delay();
    sda_low();
    i2c_delay();
    scl_low();
    i2c_delay();
}

static void i2c_stop(void)
{
    sda_low();
    i2c_delay();
    scl_release();
    i2c_delay();
    sda_release();
    i2c_delay();
}

static int i2c_write_byte(uint8_t value)
{
    int bit;
    int ack;

    for (bit = 7; bit >= 0; bit--) {
        if (((value >> bit) & 1u) != 0u) {
            sda_release();
        } else {
            sda_low();
        }
        i2c_delay();
        scl_release();
        i2c_delay();
        scl_low();
        i2c_delay();
    }

    sda_release();
    i2c_delay();
    scl_release();
    i2c_delay();
    ack = (sda_read() == 0);
    i2c_delay();
    scl_low();
    i2c_delay();
    return ack;
}

static void display_pins_init(void)
{
    LL_GPIO_InitTypeDef gpio = {0};

    /* PA5=SDA, PA6=SCL, open-drain with external 10k pull-ups. */
    gpio.Pin = LL_GPIO_PIN_5 | LL_GPIO_PIN_6;
    gpio.Mode = LL_GPIO_MODE_OUTPUT;
    gpio.OutputType = LL_GPIO_OUTPUT_OPENDRAIN;
    gpio.Speed = LL_GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Pull = LL_GPIO_PULL_NO;
    LL_GPIO_Init(GPIOA, &gpio);
    sda_release();
    scl_release();

    /* Pin5 is shared PB6/PF4-BOOT0 and drives CH1115 RES#. Keep PF4 high-Z
       and release reset through PB6 after boot. */
    LL_GPIO_SetPinPull(GPIOF, LL_GPIO_PIN_4, LL_GPIO_PULL_NO);
    LL_GPIO_SetPinMode(GPIOF, LL_GPIO_PIN_4, LL_GPIO_MODE_ANALOG);

    LL_GPIO_SetPinPull(GPIOB, LL_GPIO_PIN_6, LL_GPIO_PULL_NO);
    LL_GPIO_SetPinOutputType(GPIOB, LL_GPIO_PIN_6, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(GPIOB, LL_GPIO_PIN_6, LL_GPIO_SPEED_FREQ_VERY_HIGH);
    LL_GPIO_SetPinMode(GPIOB, LL_GPIO_PIN_6, LL_GPIO_MODE_OUTPUT);

    LL_GPIO_ResetOutputPin(GPIOB, LL_GPIO_PIN_6);
    board_delay_ms(5u);
    LL_GPIO_SetOutputPin(GPIOB, LL_GPIO_PIN_6);
    board_delay_ms(50u);
}

/* u8x8 byte interface: SSD13xx-style I2C (control byte 0x00 cmd / 0x40 data). */
static uint8_t c210_byte_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    (void)u8x8;

    switch (msg) {
    case U8X8_MSG_BYTE_INIT:
        return 1;

    case U8X8_MSG_BYTE_START_TRANSFER:
        i2c_start();
        if (!i2c_write_byte((uint8_t)(CH1115_I2C_ADDR << 1))) {
            g_i2c_ok = 0u;
        }
        return 1;

    case U8X8_MSG_BYTE_SEND: {
        const uint8_t *p = (const uint8_t *)arg_ptr;
        while (arg_int != 0u) {
            if (!i2c_write_byte(*p)) {
                g_i2c_ok = 0u;
            }
            p++;
            arg_int--;
        }
        return 1;
    }

    case U8X8_MSG_BYTE_END_TRANSFER:
        i2c_stop();
        return 1;

    default:
        return 1;
    }
}

static uint8_t c210_gpio_delay_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    (void)u8x8;
    (void)arg_ptr;

    if (msg == U8X8_MSG_DELAY_MILLI) {
        board_delay_ms(arg_int);
    }
    return 1;
}

/* Native CH1115 96x32 initialisation sequence verified on the C210 board. */
static const uint8_t c210_ch1115_init_seq[] = {
    U8X8_START_TRANSFER(),
    U8X8_C(0xAE),
    U8X8_C(0x00), U8X8_C(0x10), U8X8_C(0x40),
    U8X8_C(0x81), U8X8_C(0x48),
    U8X8_C(0x82), U8X8_C(0x03),
    U8X8_C(0xA0), U8X8_C(0xA2), U8X8_C(0xA4), U8X8_C(0xA6),
    U8X8_C(0xA8), U8X8_C(0x1F),
    U8X8_C(0xC8),
    U8X8_C(0xD3), U8X8_C(0x10),
    U8X8_C(0xD5), U8X8_C(0xB1),
    U8X8_C(0xD9), U8X8_C(0x62),
    U8X8_C(0xDB), U8X8_C(0x3F),
    U8X8_C(0x32),
    U8X8_C(0xAD), U8X8_C(0x8B),
    U8X8_C(0xAF),
    U8X8_END_TRANSFER(),
    U8X8_END()
};

static const uint8_t c210_ch1115_power_on_seq[] = {
    U8X8_START_TRANSFER(),
    U8X8_C(0xAF),
    U8X8_END_TRANSFER(),
    U8X8_END()
};

static const uint8_t c210_ch1115_power_off_seq[] = {
    U8X8_START_TRANSFER(),
    U8X8_C(0xAE),
    U8X8_END_TRANSFER(),
    U8X8_END()
};

static const uint8_t c210_ch1115_flip0_seq[] = {
    U8X8_START_TRANSFER(),
    U8X8_C(0xA0), U8X8_C(0xC8),
    U8X8_END_TRANSFER(),
    U8X8_END()
};

static const uint8_t c210_ch1115_flip1_seq[] = {
    U8X8_START_TRANSFER(),
    U8X8_C(0xA1), U8X8_C(0xC0),
    U8X8_END_TRANSFER(),
    U8X8_END()
};

static const u8x8_display_info_t c210_ch1115_display_info = {
    /* chip_enable_level = */ 0,
    /* chip_disable_level = */ 1,
    /* post_chip_enable_wait_ns = */ 20,
    /* pre_chip_disable_wait_ns = */ 10,
    /* reset_pulse_width_ms = */ 100,
    /* post_reset_wait_ms = */ 100,
    /* sda_setup_time_ns = */ 50,
    /* sck_pulse_width_ns = */ 50,
    /* sck_clock_hz = */ 8000000UL,
    /* spi_mode = */ 0,
    /* i2c_bus_clock_100kHz = */ 4,
    /* data_setup_time_ns = */ 40,
    /* write_pulse_width_ns = */ 150,
    /* tile_width = */ 12,
    /* tile_height = */ 4,
    /* default_x_offset = */ 0,
    /* flipmode_x_offset = */ 0,
    /* pixel_width = */ 96,
    /* pixel_height = */ 32
};

static uint8_t c210_display_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
    switch (msg) {
    case U8X8_MSG_DISPLAY_SETUP_MEMORY:
        u8x8_d_helper_display_setup_memory(u8x8, &c210_ch1115_display_info);
        return 1;

    case U8X8_MSG_DISPLAY_INIT:
        u8x8_cad_Init(u8x8);
        u8x8_cad_SendSequence(u8x8, c210_ch1115_init_seq);
        return 1;

    case U8X8_MSG_DISPLAY_SET_POWER_SAVE:
        u8x8_cad_SendSequence(u8x8,
            (arg_int == 0u) ? c210_ch1115_power_on_seq : c210_ch1115_power_off_seq);
        return 1;

    case U8X8_MSG_DISPLAY_SET_FLIP_MODE:
        u8x8_cad_SendSequence(u8x8,
            (arg_int == 0u) ? c210_ch1115_flip0_seq : c210_ch1115_flip1_seq);
        u8x8->x_offset = 0u;
        return 1;

#ifdef U8X8_WITH_SET_CONTRAST
    case U8X8_MSG_DISPLAY_SET_CONTRAST:
        u8x8_cad_StartTransfer(u8x8);
        u8x8_cad_SendCmd(u8x8, 0x81u);
        u8x8_cad_SendArg(u8x8, arg_int);
        u8x8_cad_EndTransfer(u8x8);
        return 1;
#endif

    case U8X8_MSG_DISPLAY_DRAW_TILE: {
        u8x8_tile_t *tile = (u8x8_tile_t *)arg_ptr;
        uint8_t x = (uint8_t)(tile->x_pos * 8u + u8x8->x_offset);
        uint8_t cnt;

        u8x8_cad_StartTransfer(u8x8);
        u8x8_cad_SendCmd(u8x8, (uint8_t)(0x10u | (x >> 4)));
        u8x8_cad_SendCmd(u8x8, (uint8_t)(x & 0x0Fu));
        u8x8_cad_SendCmd(u8x8, (uint8_t)(0xB0u + tile->y_pos));
        do {
            cnt = tile->cnt;
            u8x8_cad_SendData(u8x8, (uint8_t)(cnt * 8u), tile->tile_ptr);
            arg_int--;
        } while (arg_int != 0u);
        u8x8_cad_EndTransfer(u8x8);
        return 1;
    }

    default:
        return 0;
    }
}

int display_init(void)
{
    g_i2c_ok = 1u;
    g_display_ok = 0u;

    display_pins_init();

    u8g2_SetupDisplay(&g_u8g2, c210_display_cb, u8x8_cad_ssd13xx_fast_i2c,
                      c210_byte_cb, c210_gpio_delay_cb);
    u8g2_SetupBuffer(&g_u8g2, g_u8g2_buf, 4u,
                     u8g2_ll_hvline_vertical_top_lsb, &u8g2_cb_mirror);

    u8g2_InitDisplay(&g_u8g2);
    u8g2_SetPowerSave(&g_u8g2, 0u);

    u8g2_ClearBuffer(&g_u8g2);
    u8g2_SendBuffer(&g_u8g2);

    g_display_ok = g_i2c_ok;
    return g_i2c_ok ? 1 : 0;
}

uint8_t display_is_ok(void)
{
    return g_display_ok;
}

u8g2_t *display_get_u8g2(void)
{
    return &g_u8g2;
}

void display_set_orientation(uint8_t left_hand)
{
    g_left_hand = (uint8_t)((left_hand != 0u) ? 1u : 0u);
    u8g2_SetDisplayRotation(&g_u8g2,
        (g_left_hand != 0u) ? &u8g2_cb_mirror_vertical : &u8g2_cb_mirror);
}

void display_set_contrast(uint8_t level)
{
    u8x8_t *u8x8 = u8g2_GetU8x8(&g_u8g2);

    u8x8_cad_StartTransfer(u8x8);
    u8x8_cad_SendCmd(u8x8, 0x81u);
    u8x8_cad_SendArg(u8x8, level);
    u8x8_cad_EndTransfer(u8x8);
}

void display_clear(void)
{
    u8g2_ClearBuffer(&g_u8g2);
}

void display_draw_text(int x, int y, const char *text)
{
    display_draw_ui_text(x, y, text);
}

/* Draw up to 3 characters at 3x scale from the unified font table. */
void display_draw_text_x3(int x, int y, const char *text)
{
    const char *p = text;
    int cell_x = x;
    uint8_t n = 0u;
    uint8_t r;

    u8g2_SetDrawColor(&g_u8g2, 1u);
    while ((*p != '\0') && (n < 3u)) {
        uint16_t cp = ui_next_utf8(&p);
        const ui_font_glyph_t *g = ui_find_glyph(cp);
        n++;
        if (g == 0) {
            cell_x += 18;
            continue;
        }
        for (r = 0u; r < g->height; r++) {
            uint8_t col = 0u;
            while (col < g->width) {
                uint8_t start;
                uint8_t dy;
                if (ui_glyph_pixel(g, r, col) == 0u) {
                    col++;
                    continue;
                }
                start = col;
                while ((col < g->width) && (ui_glyph_pixel(g, r, col) != 0u)) {
                    col++;
                }
                for (dy = 0u; dy < 3u; dy++) {
                    u8g2_DrawHLine(&g_u8g2,
                        (u8g2_uint_t)(cell_x + (int)start * 3),
                        (u8g2_uint_t)(y + ((int)g->top + (int)r) * 3 + (int)dy),
                        (u8g2_uint_t)((col - start) * 3));
                }
            }
        }
        cell_x += (int)g->advance * 3;
    }
}

static uint16_t ui_next_utf8(const char **pp)
{
    const uint8_t *p = (const uint8_t *)*pp;
    uint16_t cp;

    if (p[0] < 0x80u) {
        cp = p[0];
        *pp += 1;
    } else if (((p[0] & 0xE0u) == 0xC0u) && (p[1] != 0u)) {
        cp = (uint16_t)((((uint16_t)(p[0] & 0x1Fu)) << 6) | (uint16_t)(p[1] & 0x3Fu));
        *pp += 2;
    } else if (((p[0] & 0xF0u) == 0xE0u) && (p[1] != 0u) && (p[2] != 0u)) {
        cp = (uint16_t)((((uint16_t)(p[0] & 0x0Fu)) << 12) |
                        (((uint16_t)(p[1] & 0x3Fu)) << 6) |
                        (uint16_t)(p[2] & 0x3Fu));
        *pp += 3;
    } else {
        cp = (uint16_t)'?';
        *pp += 1;
    }
    return cp;
}

static const ui_font_glyph_t *ui_find_glyph(uint16_t cp)
{
    uint16_t lo = 0u;
    uint16_t hi = ui_font_glyph_count;

    while (lo < hi) {
        uint16_t mid = (uint16_t)((lo + hi) / 2u);
        if (ui_font_glyphs[mid].codepoint == cp) {
            return &ui_font_glyphs[mid];
        }
        if (ui_font_glyphs[mid].codepoint < cp) {
            lo = (uint16_t)(mid + 1u);
        } else {
            hi = mid;
        }
    }
    return 0;
}

static uint8_t ui_glyph_pixel(const ui_font_glyph_t *g, uint8_t row, uint8_t col)
{
    uint8_t row_bytes = (uint8_t)((g->width + 7u) / 8u);
    uint8_t byte = ui_font_bitmap[g->offset + (uint16_t)row * row_bytes + (col / 8u)];
    return (uint8_t)((byte & (uint8_t)(0x80u >> (col % 8u))) != 0u);
}

int16_t display_ui_text_width(const char *text)
{
    int16_t w = 0;
    const char *p = text;

    while (*p != '\0') {
        uint16_t cp = ui_next_utf8(&p);
        const ui_font_glyph_t *g = ui_find_glyph(cp);
        w = (int16_t)(w + ((g != 0) ? (int16_t)g->advance : 5));
    }
    return w;
}

/* 10px UI font (Fusion Pixel), y is the top of the 10px line box. */
void display_draw_ui_text(int x, int y, const char *text)
{
    const char *p = text;
    int16_t cx = (int16_t)x;
    uint8_t r;

    u8g2_SetDrawColor(&g_u8g2, 1u);
    while (*p != '\0') {
        uint16_t cp = ui_next_utf8(&p);
        const ui_font_glyph_t *g = ui_find_glyph(cp);
        if (g == 0) {
            cx = (int16_t)(cx + 5);
            continue;
        }
        for (r = 0u; r < g->height; r++) {
            uint8_t col = 0u;
            while (col < g->width) {
                uint8_t start;
                if (ui_glyph_pixel(g, r, col) == 0u) {
                    col++;
                    continue;
                }
                start = col;
                while ((col < g->width) && (ui_glyph_pixel(g, r, col) != 0u)) {
                    col++;
                }
                u8g2_DrawHLine(&g_u8g2,
                    (u8g2_uint_t)(cx + (int16_t)start),
                    (u8g2_uint_t)(y + (int)g->top + (int)r),
                    (u8g2_uint_t)(col - start));
            }
        }
        cx = (int16_t)(cx + g->advance);
    }
}

int display_flush(void)
{
    g_i2c_ok = 1u;
    u8g2_SendBuffer(&g_u8g2);
    g_display_ok = g_i2c_ok;
    return g_i2c_ok ? 1 : 0;
}
