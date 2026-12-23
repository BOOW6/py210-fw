#include "display.h"

#include "board.h"
#include "py32f0xx.h"
#include "py32f0xx_ll_gpio.h"
#include "u8g2.h"

#define CH1115_I2C_ADDR 0x3Cu
#define DISPLAY_WIDTH   96u
#define DISPLAY_HEIGHT  32u

static u8g2_t g_u8g2;
static uint8_t g_u8g2_buf[DISPLAY_WIDTH * DISPLAY_HEIGHT / 8u];
static uint8_t g_i2c_ok;
static uint8_t g_display_ok;
static uint8_t g_left_hand;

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
    u8g2_SetFont(&g_u8g2, u8g2_font_6x10_tr);
    u8g2_SetFontPosTop(&g_u8g2);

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
    u8g2_DrawStr(&g_u8g2, (u8g2_uint_t)x, (u8g2_uint_t)y, text);
}

/* Draw up to 3 characters at 3x scale using the existing 6x10 font.
   The 1x glyphs are rendered into the top-left corner of the raw buffer in
   unrotated coordinates, captured, erased, and redrawn as 3x3 blocks in the
   active orientation. */
void display_draw_text_x3(int x, int y, const char *text)
{
    char tmp[4];
    uint16_t cols[18];
    uint8_t n;
    uint8_t cx;
    uint8_t cy;

    for (n = 0u; (n < 3u) && (text[n] != '\0'); n++) {
        tmp[n] = text[n];
    }
    tmp[n] = '\0';

    u8g2_SetDrawColor(&g_u8g2, 1u);
    u8g2_SetDisplayRotation(&g_u8g2, &u8g2_cb_r0);
    u8g2_DrawStr(&g_u8g2, 0u, 0u, tmp);

    /* Buffer layout for vertical_top_lsb, full height: buf[(y/8)*96 + x],
       bit (y%8). Capture 18 columns x 10 rows. */
    for (cx = 0u; cx < 18u; cx++) {
        uint16_t bits = (uint16_t)g_u8g2_buf[cx];
        bits |= (uint16_t)((uint16_t)g_u8g2_buf[DISPLAY_WIDTH + cx] << 8);
        cols[cx] = (uint16_t)(bits & 0x03FFu);
    }

    u8g2_SetDrawColor(&g_u8g2, 0u);
    for (cy = 0u; cy < 10u; cy++) {
        u8g2_DrawHLine(&g_u8g2, 0u, (u8g2_uint_t)cy, 18u);
    }
    u8g2_SetDrawColor(&g_u8g2, 1u);

    u8g2_SetDisplayRotation(&g_u8g2,
        (g_left_hand != 0u) ? &u8g2_cb_mirror_vertical : &u8g2_cb_mirror);

    for (cx = 0u; cx < (uint8_t)(n * 6u); cx++) {
        uint16_t bits = cols[cx];
        for (cy = 0u; cy < 10u; cy++) {
            if ((bits & (1u << cy)) != 0u) {
                uint8_t dy;
                for (dy = 0u; dy < 3u; dy++) {
                    u8g2_DrawHLine(&g_u8g2,
                        (u8g2_uint_t)(x + (int)cx * 3),
                        (u8g2_uint_t)(y + (int)cy * 3 + (int)dy),
                        3u);
                }
            }
        }
    }
}

int display_flush(void)
{
    g_i2c_ok = 1u;
    u8g2_SendBuffer(&g_u8g2);
    g_display_ok = g_i2c_ok;
    return g_i2c_ok ? 1 : 0;
}
