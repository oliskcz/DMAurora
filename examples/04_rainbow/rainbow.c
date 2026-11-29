/*
 * Moving rainbow.
 *
 * Build: WS2812_PROFILE_BALANCED, WS2812_MAX_LEDS>=4,
 *        WS2812_ENABLE_HUETORGB=1
 *
 * Balanced disables HueToRGB by default, so explicitly enable it for this one.
 */

#include "examples.h"

#if !WS2812_ENABLE_HUETORGB
#error "Rainbow example requires WS2812_ENABLE_HUETORGB=1"
#endif

#define RAINBOW_LEDS 4U

static uint32_t rainbow_next;
static uint8_t rainbow_hue;

void ws2812_example_rainbow_start(void)
{
    rainbow_hue = 0U;
    WS2812_Init(RAINBOW_LEDS);
    rainbow_next = HAL_GetTick();
}

void ws2812_example_rainbow_poll(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - rainbow_next) < 33U)
    {
        return;
    }
    rainbow_next = now;

    for (uint8_t led = 0U; led < RAINBOW_LEDS; led++)
    {
        uint8_t red;
        uint8_t green;
        uint8_t blue;
        uint8_t hue = (uint8_t)(rainbow_hue + (uint8_t)(led * 64U));

        HueToRGB(hue, &red, &green, &blue);
        WS2812_SetLED(led, red, green, blue);
        WS2812_SetBrightness(led, 160U);
    }

    WS2812_Send();
    rainbow_hue++;
}
