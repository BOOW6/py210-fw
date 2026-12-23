#include "input.h"

#include "py32f0xx.h"
#include "py32f0xx_ll_gpio.h"

static uint8_t g_prev_u10_level;

void input_init(void)
{
    g_prev_u10_level = 1u;
}

void input_poll(input_state_t *state)
{
    uint8_t u10 = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_7) ? 1u : 0u);

    /* Keys are active-low. */
    state->left = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_0) ? 0u : 1u);
    state->mid = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_1) ? 0u : 1u);
    state->right = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_2) ? 0u : 1u);

    /* U10 is normally closed to 3.3V (high). A high-to-low transition means
       the switch opened due to movement/vibration. */
    if (g_prev_u10_level != 0u && u10 == 0u) {
        state->u10_low_events++;
    }
    g_prev_u10_level = u10;
    state->u10_level = u10;
}
