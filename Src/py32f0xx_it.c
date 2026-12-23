#include "py32f0xx_it.h"
#include "board.h"

void NMI_Handler(void)
{
    for (;;) {
    }
}

void HardFault_Handler(void)
{
    /* PB0 is already driven low by board_init(); stay here for debugger. */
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
