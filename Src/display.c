#include "display.h"

#include "board.h"
#include "py32f0xx.h"
#include "py32f0xx_ll_gpio.h"

#define CH1115_ADDR 0x3Cu
#define DISPLAY_WIDTH 96
#define DISPLAY_PAGES 4

static uint8_t g_fb[DISPLAY_PAGES][DISPLAY_WIDTH];
static uint8_t g_display_ok;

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

static int ch_cmd(uint8_t cmd)
{
    int ok = 1;

    i2c_start();
    ok &= i2c_write_byte((uint8_t)(CH1115_ADDR << 1));
    ok &= i2c_write_byte(0x00u);
    ok &= i2c_write_byte(cmd);
    i2c_stop();
    return ok;
}

static int ch_data_burst(const uint8_t *data, uint16_t length)
{
    int ok = 1;
    uint16_t i;

    i2c_start();
    ok &= i2c_write_byte((uint8_t)(CH1115_ADDR << 1));
    ok &= i2c_write_byte(0x40u);
    for (i = 0u; i < length; i++) {
        ok &= i2c_write_byte(data[i]);
    }
    i2c_stop();
    return ok;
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

static int ch1115_init_sequence(void)
{
    static const uint8_t seq[] = {
        0xAE,
        0x00, 0x10, 0x40,
        0x81, 0x48,
        0x82, 0x03,
        0xA0, 0xA2, 0xA4, 0xA6,
        0xA8, 0x1F,
        0xC8,
        0xD3, 0x10,
        0xD5, 0xB1,
        0xD9, 0x62,
        0xDB, 0x3F,
        0x32,
        0xAD, 0x8B
    };
    uint32_t i;
    int ok = 1;

    for (i = 0u; i < (uint32_t)(sizeof(seq) / sizeof(seq[0])); i++) {
        ok &= ch_cmd(seq[i]);
    }
    return ok;
}

static int ch1115_clear_ram(void)
{
    static const uint8_t zeros[128] = {0};
    int page;
    int ok = 1;

    for (page = 0; page < DISPLAY_PAGES; page++) {
        ok &= ch_cmd((uint8_t)(0xB0 + page));
        ok &= ch_cmd(0x00);
        ok &= ch_cmd(0x10);
        ok &= ch_data_burst(zeros, (uint16_t)sizeof(zeros));
    }
    return ok;
}

int display_init(void)
{
    int ok;

    display_pins_init();
    ok = ch1115_init_sequence();
    ok &= ch1115_clear_ram();
    ok &= ch_cmd(0xAF);
    g_display_ok = (uint8_t)(ok ? 1 : 0);
    return ok;
}

uint8_t display_is_ok(void)
{
    return g_display_ok;
}

void display_clear(void)
{
    int page;
    int x;

    for (page = 0; page < DISPLAY_PAGES; page++) {
        for (x = 0; x < DISPLAY_WIDTH; x++) {
            g_fb[page][x] = 0u;
        }
    }
}

static void fb_pixel(int x, int y)
{
    if (x < 0 || x >= DISPLAY_WIDTH || y < 0 || y >= 32) {
        return;
    }
    g_fb[y >> 3][x] |= (uint8_t)(1u << (y & 7));
}

static const char g_font_chars[] = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:.-";

static const uint8_t g_font_5x7[][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, /* space */
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, /* 0 */
    {0x00, 0x42, 0x7F, 0x40, 0x00}, /* 1 */
    {0x42, 0x61, 0x51, 0x49, 0x46}, /* 2 */
    {0x21, 0x41, 0x45, 0x4B, 0x31}, /* 3 */
    {0x18, 0x14, 0x12, 0x7F, 0x10}, /* 4 */
    {0x27, 0x45, 0x45, 0x45, 0x39}, /* 5 */
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, /* 6 */
    {0x01, 0x71, 0x09, 0x05, 0x03}, /* 7 */
    {0x36, 0x49, 0x49, 0x49, 0x36}, /* 8 */
    {0x06, 0x49, 0x49, 0x29, 0x1E}, /* 9 */
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, /* A */
    {0x7F, 0x49, 0x49, 0x49, 0x36}, /* B */
    {0x3E, 0x41, 0x41, 0x41, 0x22}, /* C */
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, /* D */
    {0x7F, 0x49, 0x49, 0x49, 0x41}, /* E */
    {0x7F, 0x09, 0x09, 0x01, 0x01}, /* F */
    {0x3E, 0x41, 0x41, 0x51, 0x32}, /* G */
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, /* H */
    {0x00, 0x41, 0x7F, 0x41, 0x00}, /* I */
    {0x20, 0x40, 0x41, 0x3F, 0x01}, /* J */
    {0x7F, 0x08, 0x14, 0x22, 0x41}, /* K */
    {0x7F, 0x40, 0x40, 0x40, 0x40}, /* L */
    {0x7F, 0x02, 0x04, 0x02, 0x7F}, /* M */
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, /* N */
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, /* O */
    {0x7F, 0x09, 0x09, 0x09, 0x06}, /* P */
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, /* Q */
    {0x7F, 0x09, 0x19, 0x29, 0x46}, /* R */
    {0x46, 0x49, 0x49, 0x49, 0x31}, /* S */
    {0x01, 0x01, 0x7F, 0x01, 0x01}, /* T */
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, /* U */
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, /* V */
    {0x7F, 0x20, 0x18, 0x20, 0x7F}, /* W */
    {0x63, 0x14, 0x08, 0x14, 0x63}, /* X */
    {0x03, 0x04, 0x78, 0x04, 0x03}, /* Y */
    {0x61, 0x51, 0x49, 0x45, 0x43}, /* Z */
    {0x00, 0x36, 0x36, 0x00, 0x00}, /* : */
    {0x00, 0x60, 0x60, 0x00, 0x00}, /* . */
    {0x08, 0x08, 0x08, 0x08, 0x08}  /* - */
};

static const uint8_t *glyph_for(char c)
{
    uint32_t i;

    for (i = 0u; i < (uint32_t)(sizeof(g_font_chars) - 1u); i++) {
        if (g_font_chars[i] == c) {
            return g_font_5x7[i];
        }
    }
    return g_font_5x7[0];
}

void display_draw_text(int x, int y, const char *text)
{
    while (*text != '\0') {
        const uint8_t *glyph = glyph_for(*text);
        int col;
        int row;

        for (col = 0; col < 5; col++) {
            uint8_t bits = glyph[col];
            for (row = 0; row < 7; row++) {
                if ((bits & (1u << row)) != 0u) {
                    fb_pixel(x + col, y + row);
                }
            }
        }
        x += 6;
        text++;
    }
}

int display_flush(void)
{
    uint8_t line[DISPLAY_WIDTH];
    int page;
    int x;
    int ok = 1;

    for (page = 0; page < DISPLAY_PAGES; page++) {
        for (x = 0; x < DISPLAY_WIDTH; x++) {
            /* Right-hand view is horizontally mirrored on this panel. */
            line[x] = g_fb[page][DISPLAY_WIDTH - 1 - x];
        }
        ok &= ch_cmd((uint8_t)(0xB0 + page));
        ok &= ch_cmd(0x00);
        ok &= ch_cmd(0x10);
        ok &= ch_data_burst(line, (uint16_t)DISPLAY_WIDTH);
    }
    return ok;
}
