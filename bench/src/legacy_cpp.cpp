#include "ws2812.h"

void ws2812_cpp_translation_unit()
{
    WS2812_Init(1U);
    (void)WS2812_GetLedCount();
#if WS2812_ENABLE_LEGACY_INIT
    WS2812_InitDefault();
#endif
    WS2812_SetLED(0U, 1U, 2U, 3U);
    WS2812_SetBrightness(0U, 255U);
    WS2812_Send();
#if WS2812_ENABLE_HUETORGB
    uint8_t r, g, b;
    HueToRGB(0U, &r, &g, &b);
#endif
}
