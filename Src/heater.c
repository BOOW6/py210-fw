#include "heater.h"

#include "py32f0xx.h"
#include "py32f0xx_ll_bus.h"
#include "py32f0xx_ll_gpio.h"
#include "py32f0xx_ll_tim.h"

static uint16_t g_heater_duty;

void heater_init(void)
{
    LL_TIM_InitTypeDef tim = {0};
    LL_TIM_OC_InitTypeDef oc = {0};
    LL_GPIO_InitTypeDef gpio = {0};

    LL_GPIO_ResetOutputPin(GPIOB, LL_GPIO_PIN_0);
    LL_APB1_GRP2_EnableClock(LL_APB1_GRP2_PERIPH_TIM1);
    LL_TIM_DisableAllOutputs(TIM1);

    /* TIM1_CH2N on PB0, 24 MHz / (0 + 1) / (1199 + 1) = 20 kHz. */
    tim.Prescaler = 0u;
    tim.CounterMode = LL_TIM_COUNTERMODE_UP;
    tim.Autoreload = HEATER_PWM_PERIOD - 1u;
    tim.ClockDivision = LL_TIM_CLOCKDIVISION_DIV1;
    tim.RepetitionCounter = 0u;
    LL_TIM_Init(TIM1, &tim);

    /* CH2N is the complement of OC2REF. CCR2 = period - high duty, so
       duty=0 -> CCR2=1200 keeps CH2N low, duty=1200 -> CCR2=0 full on. */
    oc.OCMode = LL_TIM_OCMODE_PWM1;
    oc.OCState = LL_TIM_OCSTATE_ENABLE;
    oc.OCNState = LL_TIM_OCSTATE_ENABLE;
    oc.CompareValue = HEATER_PWM_PERIOD;
    oc.OCPolarity = LL_TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity = LL_TIM_OCPOLARITY_HIGH;
    oc.OCIdleState = LL_TIM_OCIDLESTATE_LOW;
    oc.OCNIdleState = LL_TIM_OCIDLESTATE_LOW;
    LL_TIM_OC_Init(TIM1, LL_TIM_CHANNEL_CH2, &oc);

    LL_TIM_EnableCounter(TIM1);
    g_heater_duty = 0u;

    gpio.Pin = LL_GPIO_PIN_0;
    gpio.Mode = LL_GPIO_MODE_ALTERNATE;
    gpio.Alternate = LL_GPIO_AF2_TIM1;
    gpio.OutputType = LL_GPIO_OUTPUT_PUSHPULL;
    gpio.Speed = LL_GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Pull = LL_GPIO_PULL_NO;
    LL_GPIO_Init(GPIOB, &gpio);
}

void heater_set_duty(uint16_t duty)
{
    if (duty > HEATER_PWM_PERIOD) {
        duty = HEATER_PWM_PERIOD;
    }

    g_heater_duty = duty;
    LL_TIM_OC_SetCompareCH2(TIM1, (uint32_t)(HEATER_PWM_PERIOD - duty));

    if (duty == 0u) {
        LL_TIM_DisableAllOutputs(TIM1);
    } else {
        LL_TIM_EnableAllOutputs(TIM1);
    }
}

void heater_disable(void)
{
    heater_set_duty(0u);
}

void heater_suspend_for_sample(void)
{
    LL_TIM_DisableAllOutputs(TIM1);
}

void heater_resume_after_sample(void)
{
    if (g_heater_duty != 0u) {
        LL_TIM_EnableAllOutputs(TIM1);
    }
}

uint16_t heater_get_duty(void)
{
    return g_heater_duty;
}

uint8_t heater_is_enabled(void)
{
    return (uint8_t)(LL_TIM_IsEnabledAllOutputs(TIM1) ? 1u : 0u);
}
