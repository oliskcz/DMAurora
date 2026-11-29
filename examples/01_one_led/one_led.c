/*
 * One LED colour cycler.
 *
 * Build: WS2812_PROFILE_BALANCED, WS2812_MAX_LEDS>=1
 * Call start after MX_*_Init(), then poll from the main loop.
 */

#include "examples.h"

static const uint8_t one_led_colours[4][3] = {
    { 255,   0,   0 },
    {   0, 255,   0 },
    {   0,   0, 255 },
    { 255, 255, 255 },
};

static uint32_t one_led_next;
static uint8_t one_led_index;

void ws2812_example_one_led_start(void)
{
    one_led_index = 0U;
    WS2812_Init(1U);
    WS2812_SetBrightness(0U, 128U);
    WS2812_SetLED(0U,
                  one_led_colours[0][0],
                  one_led_colours[0][1],
                  one_led_colours[0][2]);
    WS2812_Send();
    one_led_next = HAL_GetTick();
}

void ws2812_example_one_led_poll(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - one_led_next) < 500U)
    {
        return;
    }

    one_led_next = now;
    one_led_index = (uint8_t)((one_led_index + 1U) & 3U);

    WS2812_SetLED(0U,
                  one_led_colours[one_led_index][0],
                  one_led_colours[one_led_index][1],
                  one_led_colours[one_led_index][2]);
    WS2812_Send();
}
