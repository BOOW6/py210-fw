#include "input.h"

#include "py32f0xx.h"
#include "py32f0xx_ll_gpio.h"

static uint8_t g_prev_u10_level;
static uint8_t g_swap_left_right;

void input_init(void)
{
    g_prev_u10_level = 1u;
    g_swap_left_right = 0u;
}

void input_set_swap_left_right(uint8_t swap)
{
    g_swap_left_right = (uint8_t)((swap != 0u) ? 1u : 0u);
}

void input_poll(input_state_t *state)
{
    uint8_t u10 = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_7) ? 1u : 0u);
    uint8_t left;
    uint8_t right;

    /* Keys are active-low. */
    left = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_0) ? 0u : 1u);
    state->mid = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_1) ? 0u : 1u);
    right = (uint8_t)(LL_GPIO_IsInputPinSet(GPIOA, LL_GPIO_PIN_2) ? 0u : 1u);
    if (g_swap_left_right != 0u) {
        uint8_t tmp = left;
        left = right;
        right = tmp;
    }
    state->left = left;
    state->right = right;

    /* U10 is normally closed to 3.3V (high). A high-to-low transition means
       the switch opened due to movement/vibration. */
    if (g_prev_u10_level != 0u && u10 == 0u) {
        state->u10_low_events++;
    }
    g_prev_u10_level = u10;
    state->u10_level = u10;
}
