#include "py32f0xx_it.h"
#include "board.h"

#include "py32f0xx.h"
#include "py32f0xx_ll_gpio.h"
#include "py32f0xx_ll_tim.h"

static void force_heater_off(void)
{
    LL_TIM_DisableAllOutputs(TIM1);
    LL_GPIO_ResetOutputPin(GPIOB, LL_GPIO_PIN_0);
    LL_GPIO_SetPinMode(GPIOB, LL_GPIO_PIN_0, LL_GPIO_MODE_OUTPUT);
    LL_GPIO_SetPinOutputType(GPIOB, LL_GPIO_PIN_0, LL_GPIO_OUTPUT_PUSHPULL);
    LL_GPIO_SetPinPull(GPIOB, LL_GPIO_PIN_0, LL_GPIO_PULL_NO);
}

void NMI_Handler(void)
{
    force_heater_off();
    for (;;) {
    }
}

void HardFault_Handler(void)
{
    force_heater_off();
    for (;;) {
    }
}

void SVC_Handler(void)
{
}

void PendSV_Handler(void)
{
}

void SysTick_Handler(void)
{
    board_tick_inc();
}

void TIM16_IRQHandler(void)
{
    if (LL_TIM_IsActiveFlag_UPDATE(TIM16) != 0u) {
        LL_TIM_ClearFlag_UPDATE(TIM16);
        LL_TIM_DisableAllOutputs(TIM1);
        LL_TIM_DisableCounter(TIM1);
        LL_TIM_DisableCounter(TIM16);
    }
}
