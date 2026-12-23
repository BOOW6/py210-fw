#include "board.h"

#include "py32f0xx.h"
#include "py32f0xx_ll_bus.h"
#include "py32f0xx_ll_cortex.h"
#include "py32f0xx_ll_gpio.h"
#include "py32f0xx_ll_iwdg.h"
#include "py32f0xx_ll_rcc.h"
#include "py32f0xx_ll_utils.h"

#define BOARD_HCLK_HZ 24000000U

static volatile uint32_t g_board_tick_ms;

static void delay_loop(uint32_t count)
{
    while (count--) {
        __NOP();
    }
}

static void clock_init_24m(void)
{
    LL_RCC_HSI_Enable();
    LL_RCC_HSI_SetCalibFreq(LL_RCC_HSICALIBRATION_24MHz);
    while (LL_RCC_HSI_IsReady() == 0U) {
    }

    /* Let the HSI settle at the new frequency before timing-sensitive code. */
    delay_loop(4000u);

    LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
    LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_HSISYS);
    while (LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_HSISYS) {
    }
    LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_1);

    LL_SetSystemCoreClock(BOARD_HCLK_HZ);
    LL_Init1msTick(BOARD_HCLK_HZ);
    LL_SYSTICK_EnableIT();
    __enable_irq();
}

static void gpio_init_safe(void)
{
    LL_GPIO_InitTypeDef init = {0};

    /* PB0 drives Q1 gate: force heater OFF immediately. External 1k pulldown
       keeps it off during reset, this output-low is the first firmware action. */
    LL_GPIO_SetPinMode(GPIOB, LL_GPIO_PIN_0, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(GPIOB, LL_GPIO_PIN_0, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinSpeed(GPIOB, LL_GPIO_PIN_0, LL_GPIO_SPEED_FREQ_LOW);
    LL_GPIO_SetPinPull(GPIOB, LL_GPIO_PIN_0, LL_GPIO_PULL_NO);
    LL_GPIO_ResetOutputPin(GPIOB, LL_GPIO_PIN_0);

    /* Keys PA0/PA1/PA2 are active-low to GND, no external pull-up. */
    init.Pin = LL_GPIO_PIN_0 | LL_GPIO_PIN_1 | LL_GPIO_PIN_2;
    init.Mode = LL_GPIO_MODE_INPUT;
    init.Pull = LL_GPIO_PULL_UP;
    LL_GPIO_Init(GPIOA, &init);

    /* U10 vibration switch is normally closed to 3.3V on PA7; pulldown
       makes an open pulse a low level. */
    init.Pin = LL_GPIO_PIN_7;
    init.Mode = LL_GPIO_MODE_INPUT;
    init.Pull = LL_GPIO_PULL_DOWN;
    LL_GPIO_Init(GPIOA, &init);

    /* Leave PA13/PA14 (SWD) untouched. PB3/PF0/PF1/NRST stay reset inputs. */
}

void board_init(void)
{
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_SYSCFG);
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_PWR);

    clock_init_24m();

    LL_IOP_GRP1_EnableClock(LL_IOP_GRP1_PERIPH_GPIOA |
                            LL_IOP_GRP1_PERIPH_GPIOB |
                            LL_IOP_GRP1_PERIPH_GPIOF);
    delay_loop(200u);

    gpio_init_safe();
}

void board_watchdog_init(void)
{
    /* Freeze IWDG while the core is halted by a debugger. This only takes
       effect when the debugger holds the core in halt; normal operation and
       fault recovery still run the ~1s watchdog. */
    LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_DBGMCU);
    SET_BIT(DBGMCU->APBFZ1, DBGMCU_APB_FZ1_DBG_IWDG_STOP);

    LL_RCC_LSI_Enable();
    while (LL_RCC_LSI_IsReady() == 0u) {
    }
    LL_IWDG_Enable(IWDG);
    LL_IWDG_EnableWriteAccess(IWDG);
    LL_IWDG_SetPrescaler(IWDG, LL_IWDG_PRESCALER_32);
    LL_IWDG_SetReloadCounter(IWDG, 1024u);
    while (LL_IWDG_IsReady(IWDG) == 0u) {
    }
    LL_IWDG_ReloadCounter(IWDG);
}

void board_watchdog_feed(void)
{
    LL_IWDG_ReloadCounter(IWDG);
}

void board_tick_inc(void)
{
    g_board_tick_ms++;
}

uint32_t board_uptime_ms(void)
{
    return g_board_tick_ms;
}

void board_delay_ms(uint32_t ms)
{
    uint32_t start = g_board_tick_ms;
    while ((uint32_t)(g_board_tick_ms - start) < ms) {
        __WFI();
    }
}

void board_delay_us(uint32_t us)
{
    while (us > 0u) {
        uint32_t chunk = (us > 500u) ? 500u : us;
        uint32_t ticks = chunk * (BOARD_HCLK_HZ / 1000000u);
        uint32_t start = SysTick->VAL;
        uint32_t elapsed;

        do {
            uint32_t now = SysTick->VAL;
            if (now <= start) {
                elapsed = start - now;
            } else {
                elapsed = start + (SysTick->LOAD + 1u) - now;
            }
        } while (elapsed < ticks);

        us -= chunk;
    }
}
