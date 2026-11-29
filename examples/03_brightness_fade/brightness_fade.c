/*
 * Per-LED brightness breathing.
 *
 * Build: WS2812_PROFILE_BALANCED, WS2812_MAX_LEDS>=4
 * The cached colours stay constant; only per-LED brightness changes.
 */

#include "examples.h"

#define FADE_LEDS 4U
#define FADE_STEP 6

static uint32_t fade_next;
static int16_t fade_level;
static int16_t fade_direction;

void ws2812_example_brightness_start(void)
{
    WS2812_Init(FADE_LEDS);

    for (uint8_t led = 0U; led < FADE_LEDS; led++)
    {
        if (led == 0U)
        {
            WS2812_SetLED(led, 0U, 80U, 255U);
        }
        else if (led == 1U)
        {
            WS2812_SetLED(led, 255U, 0U, 80U);
        }
        else if (led == 2U)
        {
            WS2812_SetLED(led, 0U, 255U, 96U);
        }
        else
        {
            WS2812_SetLED(led, 255U, 160U, 0U);
        }
    }

    fade_level = 0;
    fade_direction = FADE_STEP;
    fade_next = HAL_GetTick();
    WS2812_Send();
}

void ws2812_example_brightness_poll(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - fade_next) < 16U)
    {
        return;
    }
    fade_next = now;

    fade_level += fade_direction;
    if (fade_level >= 255)
    {
        fade_level = 255;
        fade_direction = -FADE_STEP;
    }
    else if (fade_level <= 0)
    {
        fade_level = 0;
        fade_direction = FADE_STEP;
    }

    for (uint8_t led = 0U; led < FADE_LEDS; led++)
    {
        WS2812_SetBrightness(led, (uint8_t)fade_level);
    }

    WS2812_Send();
}
