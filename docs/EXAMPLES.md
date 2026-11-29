# Examples

Ready-to-add application modules are in [`../examples/`](../examples/README.md). They use `start()` and `poll()` functions so they can be called from an existing CubeMX `main.c`.

| Example | Description |
|---|---|
| [One LED](../examples/01_one_led/one_led.c) | Cycles a single LED through RGBW |
| [Multi LED](../examples/02_multi_led/multi_led.c) | Grows a chain from 1 to 4 LEDs at runtime |
| [Brightness fade](../examples/03_brightness_fade/brightness_fade.c) | Fades per-LED brightness |
| [Rainbow](../examples/04_rainbow/rainbow.c) | Uses `HueToRGB()` for a moving palette |
| [Runtime handles](../examples/05_runtime_handles/runtime_handles.c) | Passes application-owned timer and DMA handles |
| [SPI no-DMA](../examples/06_spi_no_dma/spi_no_dma.c) | Blocking SPI MOSI transport without timer DMA |

All examples assume the timer, DMA, GPIO and IRQ setup described in [Getting Started](GETTING_STARTED.md).

## One LED

```c
#include "ws2812.h"

WS2812_Init(1);
WS2812_SetLED(0, 255, 0, 0);
WS2812_Send();
```

`SetLED()` takes red, green and blue. No channel swap is needed.

To change the colour over time, update the cached colour and send again:

```c
while (1)
{
    WS2812_SetLED(0, 0, 255, 0);
    WS2812_Send();
    HAL_Delay(500);

    WS2812_SetLED(0, 0, 0, 255);
    WS2812_Send();
    HAL_Delay(500);
}
```

## Multiple LEDs

Set capacity at compile time:

```text
WS2812_MAX_LEDS=4
```

Then select the active count at runtime:

```c
WS2812_Init(4);

WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 255, 0);
WS2812_SetLED(2, 0, 0, 255);
WS2812_SetLED(3, 255, 255, 255);

WS2812_Send();
```

Changing count is allowed:

```c
WS2812_Init(2);
WS2812_Send();
```

Init preserves cached RGB, resets brightness to 255 and clears the active reset tail.

## Brightness

```c
WS2812_Init(1);
WS2812_SetLED(0, 0, 64, 255);
WS2812_SetBrightness(0, 96);
WS2812_Send();
```

Brightness is per LED. The scaling is linear:

```text
output = input * (brightness + 1) / 256
```

## Rainbow

Enable the hue helper if the selected profile disables it:

```text
WS2812_ENABLE_HUETORGB=1
```

```c
for (uint8_t led = 0; led < 4; led++)
{
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t hue = (uint8_t)(base_hue + led * 64U);

    HueToRGB(hue, &r, &g, &b);
    WS2812_SetLED(led, r, g, b);
}

WS2812_Send();
base_hue++;
```

## Runtime timer and DMA

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 2);
WS2812_SetLED(0, 0, 96, 255);
WS2812_SetLED(1, 255, 72, 0);
WS2812_Send();
```

The application must configure the selected timer, GPIO AF, DMA update request, DMA clock and IRQ before this call.

## SPI without DMA

Enable:

```text
WS2812_ENABLE_SPI_FALLBACK=1
```

Configure SPI as 8-bit, MSB first, mode 0, 2.4 MHz. Connect MOSI to the LED data input.

```c
WS2812_InitSPI(2);

WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 0, 255);

if (WS2812_SendSPI(&hspi1) != HAL_OK)
{
    /* SPI transfer failed */
}
```

No timer, DMA channel or DMA IRQ is used. The call blocks for the frame duration.

## Legacy init

```c
WS2812_InitDefault();
```

Equivalent to `WS2812_Init(WS2812_LED_COUNT)`. Requires `WS2812_ENABLE_LEGACY_INIT != 0`.

## Notes

- `Send()` is blocking but a frame is short: 130 µs for one LED at 80 reset slots.
- Keep `Send()` in one context.
- A new frame can reuse cached values.
- Only one effect should own the driver at a time.
- Example timing uses `HAL_GetTick()`, so SysTick must run.

For build definitions and integration, see [examples/README.md](../examples/README.md). For symptoms, see [Troubleshooting](TROUBLESHOOTING.md).
