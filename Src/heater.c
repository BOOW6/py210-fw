#include "heater.h"

#include "py32f0xx.h"
#include "py32f0xx_ll_bus.h"
#include "py32f0xx_ll_gpio.h"
#include "py32f0xx_ll_tim.h"

static uint16_t g_heater_duty;
static uint32_t g_burst_ticks;

void heater_init(void)
{
    LL_TIM_InitTypeDef tim = {0};
    LL_TIM_OC_InitTypeDef oc = {0};
    LL_GPIO_InitTypeDef gpio = {0};

    LL_GPIO_ResetOutputPin(GPIOB, LL_GPIO_PIN_0);
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_TIM1);
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_TIM16);

    LL_TIM_DisableAllOutputs(TIM1);
    LL_TIM_DisableCounter(TIM1);
    LL_TIM_DisableCounter(TIM16);

    /* TIM1: original proven 20 kHz carrier on CH2N (PB0).
       Gating 20 kHz PWM keeps 20 V input current smooth and avoids
       over-current tripping a PD charger. */
    tim.Prescaler = 0u;
    tim.CounterMode = LL_TIM_COUNTERMODE_UP;
    tim.Autoreload = HEATER_PWM_PERIOD - 1u;
    tim.ClockDivision = LL_TIM_CLOCKDIVISION_DIV1;
    tim.RepetitionCounter = 0u;
    LL_TIM_Init(TIM1, &tim);

    oc.OCMode = LL_TIM_OCMODE_PWM1;
    oc.OCState = LL_TIM_OCSTATE_ENABLE;
    oc.OCNState = LL_TIM_OCSTATE_ENABLE;
    oc.CompareValue = HEATER_PWM_PERIOD;
    oc.OCPolarity = LL_TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity = LL_TIM_OCPOLARITY_HIGH;
    oc.OCIdleState = LL_TIM_OCIDLESTATE_LOW;
    oc.OCNIdleState = LL_TIM_OCIDLESTATE_LOW;
    LL_TIM_OC_Init(TIM1, LL_TIM_CHANNEL_CH2, &oc);
    LL_TIM_ClearFlag_UPDATE(TIM1);

    /* TIM16: burst-window one-shot timer, 4 us per tick. */
    tim.Prescaler = 95u;
    tim.CounterMode = LL_TIM_COUNTERMODE_UP;
    tim.Autoreload = 1u;
    tim.ClockDivision = LL_TIM_CLOCKDIVISION_DIV1;
    tim.RepetitionCounter = 0u;
    LL_TIM_Init(TIM16, &tim);
    LL_TIM_SetOnePulseMode(TIM16, LL_TIM_ONEPULSEMODE_SINGLE);
    LL_TIM_ClearFlag_UPDATE(TIM16);
    LL_TIM_EnableIT_UPDATE(TIM16);
    NVIC_SetPriority(TIM16_IRQn, 0);
    NVIC_EnableIRQ(TIM16_IRQn);

    g_heater_duty = 0u;
    g_burst_ticks = 0u;

    gpio.Pin = LL_GPIO_PIN_0;
    gpio.Mode = LL_GPIO_MODE_ALTERNATE;
    gpio.Alternate = LL_GPIO_AF2_TIM1;
    gpio.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
    gpio.Speed = LL_GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Pull = LL_GPIO_PULL_NO;
    LL_GPIO_Init(GPIOB, &gpio);
}

void heater_start_burst(uint16_t pwm_duty, uint32_t burst_ticks)
{
    LL_TIM_DisableAllOutputs(TIM1);
    LL_TIM_DisableCounter(TIM1);
    LL_TIM_DisableCounter(TIM16);
    LL_TIM_ClearFlag_UPDATE(TIM1);
    LL_TIM_SetCounter(TIM1, 0u);
    LL_TIM_ClearFlag_UPDATE(TIM16);
    LL_TIM_SetCounter(TIM16, 0u);

    if ((pwm_duty == 0u) || (burst_ticks == 0u)) {
        LL_TIM_OC_SetCompareCH2(TIM1, HEATER_PWM_PERIOD);
        g_heater_duty = 0u;
        g_burst_ticks = 0u;
        return;
    }
    if (pwm_duty > HEATER_PWM_PERIOD) {
        pwm_duty = HEATER_PWM_PERIOD;
    }
    if (burst_ticks > 65534u) {
        burst_ticks = 65534u;
    }

    LL_TIM_OC_SetCompareCH2(TIM1, (uint32_t)(HEATER_PWM_PERIOD - pwm_duty));
    LL_TIM_EnableCounter(TIM1);
    LL_TIM_EnableAllOutputs(TIM1);

    LL_TIM_SetAutoReload(TIM16, burst_ticks);
    g_burst_ticks = burst_ticks;
    g_heater_duty = (uint16_t)(((uint32_t)pwm_duty * burst_ticks +
                                (HEATER_PERIOD_TICKS / 2u)) /
                               HEATER_PERIOD_TICKS);
    LL_TIM_EnableCounter(TIM16);
}

void heater_disable(void)
{
    LL_TIM_DisableAllOutputs(TIM1);
    LL_TIM_DisableCounter(TIM1);
    LL_TIM_DisableCounter(TIM16);
    LL_TIM_ClearFlag_UPDATE(TIM1);
    LL_TIM_ClearFlag_UPDATE(TIM16);
    LL_TIM_OC_SetCompareCH2(TIM1, HEATER_PWM_PERIOD);
    g_heater_duty = 0u;
    g_burst_ticks = 0u;
}

void heater_suspend_for_sample(void)
{
    LL_TIM_DisableAllOutputs(TIM1);
    LL_TIM_DisableCounter(TIM1);
    LL_TIM_DisableCounter(TIM16);
    LL_TIM_ClearFlag_UPDATE(TIM16);
}

void heater_resume_after_sample(void)
{
}

uint16_t heater_get_duty(void)
{
    return g_heater_duty;
}

uint32_t heater_get_pulse_ticks(void)
{
    return g_burst_ticks;
}

uint8_t heater_is_enabled(void)
{
    return (uint8_t)(LL_TIM_IsEnabledAllOutputs(TIM1) ? 1u : 0u);
}
