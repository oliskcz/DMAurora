# Examples

Copy these examples into the `main.c` of a project that already has the timer, GPIO, DMA and IRQ configured. Each example assumes the initialization calls occur after the generated `MX_*_Init()` functions.

Ready-to-compile application modules are also available in [`../examples/`](../examples/README.md). They use `start()`/`poll()` functions so they can be inserted into a generated CubeMX project without replacing `main.c`.

The snippets on this page are standalone walkthroughs. They are ordered from simplest to most involved.

- [Example 0: Use your own timer and DMA handles](#example-0-use-your-own-timer-and-dma-handles)
- [Example 1: One LED](#example-1-one-led)
- [Example 2: Multiple LEDs and runtime growth](#example-2-multiple-leds-and-runtime-growth)
- [Example 3: Per-LED brightness](#example-3-per-led-brightness)
- [Example 4: Rainbow](#example-4-rainbow)
- [Example 5: Nonblocking animation loop](#example-5-nonblocking-animation-loop)
- [Example 6: Safe first bring-up](#example-6-safe-first-bring-up)
- [Example 7: Legacy Init](#example-7-legacy-init)

---

## Example 0: Use your own timer and DMA handles

**Level:** Intermediate
**Shows:** Runtime timer/channel/DMA selection
**Requires:** `WS2812_ENABLE_RUNTIME_HANDLES=1`

Use this when the timer and DMA are already initialized by the application and you do not want a fixed `TIM3` / channel / DMA handle.

```c
#include "main.h"
#include "ws2812.h"

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();
    MX_DMA_Init();
    MX_TIM4_Init();

    /* The project owns timer, GPIO AF, DMA channel, clock and IRQ. */
    WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);

    WS2812_SetLED(0, 0, 64, 255);
    WS2812_Send();

    while (1)
    {
        /* Later: keep handles and change only the active count. */
        WS2812_Init(3);
        WS2812_SetLED(0, 255, 0, 0);
        WS2812_SetLED(1, 0, 255, 0);
        WS2812_SetLED(2, 0, 0, 255);
        WS2812_Send();
        HAL_Delay(500);
    }
}
```

### Check

- `htim4` is in PWM mode 1 with compare preload.
- Its update event is the DMA request.
- `hdma_tim4_up` uses the required halfword/byte sizes.
- The DMA IRQ calls `HAL_DMA_IRQHandler(&hdma_tim4_up)`.
- The LED pin has the correct TIM4 alternate function.

Disable timing validation only if you have independently verified all of the above.

---

## Example 1: One LED

**Level:** Beginner
**Shows:** Init, SetLED, Send
**Typical frame time:** 130 µs

This is the smallest useful program and the best first test.

```c
#include "main.h"
#include "ws2812.h"

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();
    MX_DMA_Init();
    MX_TIM3_Init();

    WS2812_Init(1);                    /* One active LED */

    WS2812_SetLED(0, 0, 64, 255);      /* API order is RGB */
    WS2812_Send();                     /* Show once */

    while (1)
    {
        /* Nothing else: the LED keeps its last value. */
    }
}
```

### Colour test

```c
WS2812_SetLED(0, 255, 0, 0);           /* red */
WS2812_Send();
HAL_Delay(500);

WS2812_SetLED(0, 0, 255, 0);           /* green */
WS2812_Send();
HAL_Delay(500);

WS2812_SetLED(0, 0, 0, 255);           /* blue */
WS2812_Send();
HAL_Delay(500);
```

### What to check

- LED0 lights.
- Red, green and blue appear in the expected order.
- `WS2812_Send()` returns instead of hanging.
- The data pin shows narrow PWM pulses during Send.

**Next:** add more LEDs.

---

## Example 2: Multiple LEDs and runtime growth

**Level:** Beginner
**Shows:** Runtime count, capacity, shutdown of unused LEDs
**Build:** `WS2812_MAX_LEDS` at least 4

```c
WS2812_Init(1);
WS2812_SetLED(0, 255, 0, 0);
WS2812_Send();
HAL_Delay(500);

/* Grow to four LEDs. Cached colours are preserved. */
WS2812_Init(4);

WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 255, 0);
WS2812_SetLED(2, 0, 0, 255);
WS2812_SetLED(3, 255, 255, 255);
WS2812_Send();
HAL_Delay(500);

/* Shrink back to two LEDs. LEDs 2 and 3 are no longer transmitted. */
WS2812_Init(2);
WS2812_Send();
```

### Important

- `WS2812_Init(count)` resets every brightness to 255.
- Cached RGB values survive.
- Newly grown LEDs begin with their previous cached colour, usually black on first use.
- Set every active LED after growing if you need a fully defined picture.

### Simple walking light

```c
WS2812_Init(4);

while (1)
{
    for (uint8_t i = 0; i < 4; i++)
    {
        for (uint8_t j = 0; j < 4; j++)
        {
            if (i == j)
            {
                WS2812_SetLED(j, 255, 80, 0);
            }
            else
            {
                WS2812_SetLED(j, 0, 0, 0);
            }
        }
        WS2812_Send();
        HAL_Delay(200);
    }
}
```

---

## Example 3: Brightness

**Level:** Beginner
**Shows:** Per-LED brightness scaling
**API:** [`WS2812_SetBrightness`](API.md#ws2812_setbrightness)

Set a colour once, then fade its brightness:

```c
WS2812_Init(1);
WS2812_SetLED(0, 0, 64, 255);

while (1)
{
    for (uint16_t level = 0; level <= 255; level++)
    {
        WS2812_SetBrightness(0, (uint8_t)level);
        WS2812_Send();
        HAL_Delay(4);
    }

    for (uint16_t level = 255; level > 0; level--)
    {
        WS2812_SetBrightness(0, (uint8_t)(level - 1));
        WS2812_Send();
        HAL_Delay(4);
    }
}
```

### Different brightness per LED

```c
WS2812_Init(4);

WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 255, 0, 0);
WS2812_SetLED(2, 255, 0, 0);
WS2812_SetLED(3, 255, 0, 0);

WS2812_SetBrightness(0, 255);
WS2812_SetBrightness(1, 192);
WS2812_SetBrightness(2, 96);
WS2812_SetBrightness(3, 24);

WS2812_Send();
```

### Notes

- Brightness 0 is black.
- There is no global brightness setting.
- There is no gamma correction; use an application-level lookup table if required.
- Calling Init resets all brightness values to 255.

---

## Example 4: Rainbow

**Level:** Intermediate
**Shows:** `HueToRGB()`, animation
**Requires:** `WS2812_ENABLE_HUETORGB=1`

Balanced, Fastest and Smallest disable Hue/demo by default. Add:

```text
WS2812_ENABLE_HUETORGB=1
```

to those profiles for this example. Or use the safe default/Compact, where Hue is already enabled.

```c
#include "main.h"
#include "ws2812.h"

#define LED_COUNT 4

int main(void)
{
    uint8_t hue = 0;

    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();
    MX_DMA_Init();
    MX_TIM3_Init();

    WS2812_Init(LED_COUNT);

    while (1)
    {
        for (uint16_t i = 0; i < LED_COUNT; i++)
        {
            uint8_t red;
            uint8_t green;
            uint8_t blue;
            uint8_t led_hue = (uint8_t)(hue + (uint8_t)(i * 64U));

            HueToRGB(led_hue, &red, &green, &blue);
            WS2812_SetLED((uint8_t)i, red, green, blue);
        }

        WS2812_Send();
        hue++;
        HAL_Delay(20);
    }
}
```

### Expected result

- Four LEDs show related hues.
- The pattern moves through the colour wheel.
- Frame transmission itself is 220 µs for four LEDs at reset=80.
- The visible animation rate is limited by the 20 ms application delay.

### CPU vs frame rate

Encoding time is short compared with the DMA frame. Animation smoothness is usually controlled by your `HAL_Delay()` or scheduler, not by encoder micro-optimizations.

---

## Example 5: Nonblocking animation loop

**Level:** Intermediate
**Shows:** Using Send() as a blocking “show” inside a cooperative loop

Although `Send()` blocks for the wire frame, it is much shorter than a typical animation interval. Keep the API single-owner and schedule frames with time:

```c
static uint32_t last_frame;
static uint8_t position;

/* Call WS2812_Init(4) once during application setup. */
void ws2812_animation_poll(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - last_frame) < 50U)
    {
        return;
    }
    last_frame = now;

    for (uint8_t i = 0; i < 4; i++)
    {
        if (i == position)
        {
            WS2812_SetLED(i, 0, 128, 255);
        }
        else
        {
            WS2812_SetLED(i, 0, 0, 0);
        }
    }

    WS2812_Send();
    position = (uint8_t)((position + 1U) & 3U);
}
```

Call `ws2812_animation_poll()` from the main loop. Do not call it from multiple tasks.

### If the application cannot block

This driver has no asynchronous API. Options:

- Run Send in one dedicated task and signal it from others.
- Add an application state machine that owns the driver.
- Use a different driver with background DMA and double buffering.

Do not call Send from an interrupt.

---

## Example 6: Safe first bring-up

**Level:** Beginner / hardware debugging
**Shows:** Safe tradeoffs

Use no profile macro and keep a small capacity while proving the board:

```text
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

(or the G0 values and mappings).

```c
WS2812_Init(1);
WS2812_SetLED(0, 8, 8, 8);             /* low brightness test */
WS2812_Send();

while (1)
{
    WS2812_SetLED(0, 64, 0, 0);
    WS2812_Send();
    HAL_Delay(500);

    WS2812_SetLED(0, 0, 64, 0);
    WS2812_Send();
    HAL_Delay(500);
}
```

The safe profile gives the most informative failure at Init. Once correct:

- switch to Balanced for size/CPU;
- add direct start if desired;
- verify DMA/GPIO reuse assumptions;
- reduce capacity to actual needs.

### First test order

1. One LED.
2. Red only.
3. Green only.
4. Blue only.
5. Multiple LEDs.
6. Runtime growth/shrink.
7. Animation timing.
8. Final profile.

---

## Example 7: Legacy Init

**Level:** Migration
**Shows:** `InitDefault()` and `WS2812_LED_COUNT`

```text
WS2812_LED_COUNT=2
WS2812_ENABLE_LEGACY_INIT=1
```

```c
WS2812_InitDefault();                    /* same as Init(2) */
WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 0, 255);
WS2812_Send();
```

For new code:

```c
WS2812_Init(2);
```

See [Migration](MIGRATION.md).

---

## Example checklist

Before running an example:

- [ ] Timer/DMA/GPIO configured for the actual MCU
- [ ] C0/G0-specific compile definitions present
- [ ] DMA IRQ enabled and routed to the correct handle
- [ ] Capacity is at least the requested count
- [ ] `WS2812_Init(count)` called before Send
- [ ] `WS2812_ENABLE_HUETORGB=1` if using HueToRGB
- [ ] LED supply and ground connected

---

Next: [Performance](PERFORMANCE.md) · [Troubleshooting](TROUBLESHOOTING.md) · [API Reference](API.md)
