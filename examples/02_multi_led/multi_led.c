/*
 * Runtime chain growth: 1 -> 2 -> 3 -> 4 LEDs.
 *
 * Build: WS2812_PROFILE_BALANCED, WS2812_MAX_LEDS=4
 * The active count changes with WS2812_Init(count); capacity stays 4.
 */

#include "examples.h"

#define MULTI_LED_CAPACITY 4U

static uint32_t multi_led_next;
static uint8_t multi_led_count;
static uint8_t multi_led_position;

void ws2812_example_multi_led_start(void)
{
    multi_led_count = 1U;
    multi_led_position = 0U;

    WS2812_Init(multi_led_count);
    WS2812_SetLED(0U, 32U, 0U, 0U);
    WS2812_Send();

    multi_led_next = HAL_GetTick();
}

void ws2812_example_multi_led_poll(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - multi_led_next) < 700U)
    {
        return;
    }
    multi_led_next = now;

    if (multi_led_count < MULTI_LED_CAPACITY)
    {
        multi_led_count++;
        WS2812_Init(multi_led_count);

        /* Init resets brightness and preserves cached RGB.  Clear the frame
           explicitly so every newly active LED starts black. */
        for (uint8_t led = 0U; led < multi_led_count; led++)
        {
            WS2812_SetLED(led, 0U, 0U, 0U);
            WS2812_SetBrightness(led, 255U);
        }
        multi_led_position = 0U;
    }
    else
    {
        multi_led_position = (uint8_t)((multi_led_position + 1U) % multi_led_count);
    }

    for (uint8_t led = 0U; led < multi_led_count; led++)
    {
        if (led == multi_led_position)
        {
            WS2812_SetLED(led, 255U, 96U, 0U);
        }
        else
        {
            WS2812_SetLED(led, 0U, 0U, 0U);
        }
    }

    WS2812_Send();
}
