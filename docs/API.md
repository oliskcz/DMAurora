# API reference

**Level:** All levels
**Time to find an answer:** 2–5 minutes
**Prerequisites:** [Getting Started](GETTING_STARTED.md)
**Header:** `#include "ws2812.h"`

The API uses a small, explicit lifecycle:

```c
WS2812_Init(count);       /* 1. configure hardware and active length */
WS2812_SetLED(...);       /* 2. cache colours */
WS2812_SetBrightness(...);/*    optionally scale each LED */
WS2812_Send();            /* 3. encode if needed and transmit */
```

Functions use STM32 C naming (`WS2812_...`) rather than Arduino class methods. The pattern is intentionally close to FastLED/NeoPixel: set cached values, then call one “show” function.

---

## Contents

- [Function overview](#function-overview)
- [`WS2812_Init`](#ws2812_init)
- [`WS2812_InitWithHandles`](#ws2812_initwithhandles)
- [`WS2812_GetLedCount`](#ws2812_getledcount)
- [`WS2812_SetLED`](#ws2812_setled)
- [`WS2812_SetBrightness`](#ws2812_setbrightness)
- [`WS2812_Send`](#ws2812_send)
- [`WS2812_InitDefault`](#ws2812_initdefault)
- [`HueToRGB`](#huetorgb)
- [`WS2812_Example1`](#ws2812_example1)
- [Lifecycle and state](#lifecycle-and-state)
- [Error handling](#error-handling)
- [Threading and interrupts](#threading-and-interrupts)
- [Versioning](#versioning)

---

## Function overview

| Function | Call it to… | Returns |
|---|---|---|
| `WS2812_Init(uint16_t led_count)` | Configure timer/DMA path and set the active chain length | `void` |
| `WS2812_InitWithHandles(timer, channel, dma, led_count)` | Optional runtime-handle initialization | `void` |
| `WS2812_GetLedCount()` | Read the active chain length | `uint16_t` |
| `WS2812_SetLED(led, r, g, b)` | Cache one LED colour | `void` |
| `WS2812_SetBrightness(led, level)` | Cache one per-LED brightness | `void` |
| `WS2812_Send()` | Encode and transmit the current frame | `void` |
| `WS2812_InitDefault()` | Initialize using legacy `WS2812_LED_COUNT` | `void` |
| `HueToRGB(h, &r, &g, &b)` | Convert a hue byte to RGB | `void` |
| `WS2812_Example1()` | Run the optional legacy demo step | `void` |

Conditional functions:

- `WS2812_InitWithHandles()` exists when `WS2812_ENABLE_RUNTIME_HANDLES != 0` (default off).
- `WS2812_InitDefault()` exists when `WS2812_ENABLE_LEGACY_INIT != 0` (default on).
- `HueToRGB()` and `WS2812_Example1()` exist when `WS2812_ENABLE_HUETORGB != 0` (default on; off in Balanced/Fastest/Smallest).

---

## `WS2812_Init`

```c
void WS2812_Init(uint16_t led_count);
```

### Description

Configures the driver for an active strip length and prepares the timer/DMA path.

This is the first driver function to call. It must run after the project has initialized the timer, GPIO, DMA clock and MSP. It may be called again later to change the active LED count.

### Syntax

```c
WS2812_Init(led_count);
```

### Parameters

| Parameter | Type | Range | Meaning |
|---|---|---|---|
| `led_count` | `uint16_t` | 1..`WS2812_MAX_LEDS` | Number of LEDs transmitted per frame |

### Returns

None.

### What Init changes

- Sets the active transmit count.
- Clears the active reset window.
- Resets **every** cached brightness in the capacity array to 255.
- Leaves cached RGB colours unchanged.
- Forces the next `Send()` to re-encode the frame.
- Configures/reuses DMA as selected by the active profile.
- Links DMA to the TIM3 update request and installs callbacks.
- Validates the timer when `WS2812_VALIDATE_TIMING=1`.
- Checks TIM3 exclusivity when `WS2812_REQUIRE_EXCLUSIVE_TIM3=1`.
- Configures the GPIO unless the profile reuses MSP post-init.

### Errors

Invalid counts call `Error_Handler()`:

- `0`
- Greater than `WS2812_MAX_LEDS`
- Any value other than `WS2812_FIXED_LED_COUNT` in a fixed-count build

Invalid timer, DMA or exclusivity conditions also call `Error_Handler()` in configurations that enable those checks. The driver returns without proceeding if the handler returns.

### Example

```c
WS2812_Init(1);       /* One LED */
WS2812_Init(4);       /* Later, up to capacity 4 */
```

### Notes

- Capacity and active count are different. `WS2812_MAX_LEDS` is RAM capacity; `Init()` selects the active length.
- Repeated Init is supported, but **not during an active Send**.
- Calling Init with the same count still clears the reset tail, resets brightness and marks the frame dirty.
- `WS2812_GetLedCount()` returns 0 until the first successful Init.
- Do not call Init from an ISR or while another context is using the driver.
- When `WS2812_ENABLE_RUNTIME_HANDLES=1`, call `WS2812_InitWithHandles()` first. `WS2812_Init(count)` then changes only the count using the already selected timer/DMA and does not configure GPIO, DMA, clocks or NVIC.

### See also

[`WS2812_GetLedCount`](#ws2812_getledcount) · [`WS2812_InitWithHandles`](#ws2812_initwithhandles) · [Capacity vs active count](CONFIGURATION.md#capacity-versus-active-count)

---

## `WS2812_InitWithHandles`

```c
#if WS2812_ENABLE_RUNTIME_HANDLES
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer,
                            uint32_t channel,
                            DMA_HandleTypeDef *dma,
                            uint16_t led_count);
#endif
```

### Description

Selects a timer, channel and DMA handle supplied by the application instead of the compile-time `WS2812_TIM_HANDLE` / `WS2812_TIM_CHANNEL` / `WS2812_DMA_HANDLE` defaults.

This is the API to use when the project’s timer instance or channel is decided at integration time, for example:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

### Enable it

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

The function is not compiled in the default build. This keeps pointer indirection, dynamic channel mapping and extra validation code out of the zero-overhead static path.

### Parameters

| Parameter | Type | Meaning |
|---|---|---|
| `timer` | `TIM_HandleTypeDef *` | Application-owned initialized PWM timer |
| `channel` | `uint32_t` | `TIM_CHANNEL_1` .. `TIM_CHANNEL_4` |
| `dma` | `DMA_HandleTypeDef *` | Application-owned DMA handle for the timer update request |
| `led_count` | `uint16_t` | Active count, 1..`WS2812_MAX_LEDS` |

### Returns

None.

### What the application must already provide

- Timer clock enabled, PSC/ARR configured for 800 kHz
- Selected channel in PWM mode 1, active high, compare preload enabled
- GPIO alternate function for that timer channel
- DMA channel configured for the timer **update** request
- PSIZE=HALFWORD, MSIZE matching byte/halfword mode, normal mode, memory increment
- DMA clock and IRQ enabled
- IRQ handler calling `HAL_DMA_IRQHandler(dma)`

`InitWithHandles()` does **not** call `HAL_DMA_Init()`, `HAL_GPIO_Init()`, enable the DMA clock, configure NVIC, or overwrite the supplied DMA instance. It installs the driver callbacks, links DMA to `TIM_DMA_ID_UPDATE`, validates the timer when enabled, and prepares the frame state.

### Errors

`Error_Handler()` is called for:

- NULL timer or DMA pointer
- NULL timer/DMA instance
- Invalid channel
- Invalid LED count
- Invalid timer configuration when validation is enabled
- Busy/re-entrant initialization when the busy guard is enabled

Invalid arguments do not replace the currently selected handles.

### Example

```c
#include "main.h"
#include "ws2812.h"

TIM_HandleTypeDef htim4;
DMA_HandleTypeDef hdma_tim4_up;

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();
    MX_DMA_Init();
    MX_TIM4_Init();                    /* project-generated */

    WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
    WS2812_SetLED(0, 0, 64, 255);
    WS2812_Send();

    while (1)
    {
    }
}
```

Changing count afterward keeps the selected handles:

```c
WS2812_Init(4);                        /* same timer/DMA, four LEDs */
```

In a runtime-handle build, `WS2812_Init(count)` requires that handles were selected first. It reports an error before InitWithHandles rather than silently falling back to compile-time defaults.

### Notes

- Call only while the driver is idle.
- Do not change handles while a frame is active.
- The selected timer must be dedicated to this driver.
- Advanced timers (for example TIM1) are supported by direct and HAL start; direct start enables their main output.
- Switching from runtime handles back to compile-time handles is not automatic. Restart the project’s handle selection explicitly if needed.
- Header inclusion requires `main.h`/HAL types in this mode.
- Cost is higher than the macro-configured path because the driver stores and dereferences handle/channel pointers.

### See also

[Configuration: runtime handles](CONFIGURATION.md#runtime-timer-and-dma-handles) · [Hardware setup](HARDWARE.md) · [`WS2812_Init`](#ws2812_init)

---

## `WS2812_GetLedCount`

```c
uint16_t WS2812_GetLedCount(void);
```

### Description

Returns the currently active LED count selected by the last successful `WS2812_Init(count)`.

### Syntax

```c
uint16_t count = WS2812_GetLedCount();
```

### Parameters

None.

### Returns

| Value | Meaning |
|---|---|
| `0` | Driver has not been initialized |
| `1..WS2812_MAX_LEDS` | Active count |

### Example

```c
WS2812_Init(3);

if (WS2812_GetLedCount() != 3)
{
    /* Initialization did not take effect. */
}
```

### Notes

This function is safe to call before Init. It does not touch hardware.

### See also

[`WS2812_Init`](#ws2812_init)

---

## `WS2812_SetLED`

```c
void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
```

### Description

Stores one LED colour in the cached frame. The colour is not transmitted until `WS2812_Send()`.

The public argument order is **red, green, blue**. The driver converts it to the **green, red, blue** order required by WS2812B wire protocol.

### Syntax

```c
WS2812_SetLED(led_index, red, green, blue);
```

### Parameters

| Parameter | Type | Range | Meaning |
|---|---|---|---|
| `led` | `uint8_t` | 0..active count−1 | LED index, first LED is 0 |
| `red` | `uint8_t` | 0..255 | Red channel |
| `green` | `uint8_t` | 0..255 | Green channel |
| `blue` | `uint8_t` | 0..255 | Blue channel |

### Returns

None.

### Example

```c
WS2812_Init(4);

WS2812_SetLED(0, 255, 0, 0);       /* red */
WS2812_SetLED(1, 0, 255, 0);       /* green */
WS2812_SetLED(2, 0, 0, 255);       /* blue */
WS2812_SetLED(3, 255, 255, 255);   /* white */

WS2812_Send();
```

### Notes

- Out-of-range indices are ignored. They do not call `Error_Handler()`.
- The index limit is the active count, not capacity.
- Setter calls mark the frame dirty unless the value already matches and `WS2812_ENABLE_SETTER_COMPARE=1`.
- Do not call this concurrently with `Send()`.
- If `WS2812_ENABLE_DIRTY_SKIP=0`, every setter still marks/causes an encode on Send, but the frame is always encoded.
- WS2812B is RGB, not RGBW. There is no white-channel parameter.

### See also

[`WS2812_SetBrightness`](#ws2812_setbrightness) · [`WS2812_Send`](#ws2812_send)

---

## `WS2812_SetBrightness`

```c
void WS2812_SetBrightness(uint8_t led, uint8_t brightness);
```

### Description

Stores a per-LED brightness scale. It is applied to all three channels when the frame is encoded.

### Syntax

```c
WS2812_SetBrightness(led_index, level);
```

### Parameters

| Parameter | Type | Range | Meaning |
|---|---|---|---|
| `led` | `uint8_t` | 0..active count−1 | LED index |
| `brightness` | `uint8_t` | 0..255 | Per-LED output scale |

### Scaling rule

```text
output_channel = (input_channel * (brightness + 1)) >> 8
```

| Brightness | Result |
|---:|---|
| 0 | Black |
| 1 | Very dim, effectively 1/256 scale |
| 128 | Approximately half |
| 254 | Almost full |
| 255 | Full |

### Returns

None.

### Example

```c
WS2812_Init(1);
WS2812_SetLED(0, 0, 64, 255);  /* blue-ish */
WS2812_SetBrightness(0, 128);
WS2812_Send();
```

Fade one LED:

```c
for (uint16_t level = 0; level <= 255; level++)
{
    WS2812_SetBrightness(0, (uint8_t)level);
    WS2812_Send();
    HAL_Delay(4);
}
```

### Notes

- `WS2812_Init(count)` resets every cached brightness to 255.
- Out-of-range indices are ignored.
- There is no gamma correction.
- Brightness modifies cached scaling, not the cached RGB value.
- The driver has no global brightness layer; apply your own scale to RGB before `SetLED()` if needed.

### See also

[`WS2812_SetLED`](#ws2812_setled) · [Brightness examples](EXAMPLES.md#brightness)

---

## `WS2812_Send`

```c
void WS2812_Send(void);
```

### Description

Transmits one complete WS2812B frame: leading low slots, 24 GRB bits for every active LED, then the reset-low tail.

This is the “show” operation. It is blocking and returns after DMA finishes and the timer is stopped.

### Syntax

```c
WS2812_Send();
```

### Parameters

None.

### Returns

None.

### Example

```c
WS2812_Init(2);
WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 0, 255);
WS2812_Send();
```

### Behaviour

1. Returns immediately if not initialized (default configuration).
2. Rejects a re-entrant Send if the busy guard is enabled.
3. Rejects active foreign TIM3 channels if exclusivity checking is enabled.
4. Optionally restarts the timer/DMA into a known-low state.
5. Re-encodes the frame only when dirty (default).
6. Issues a pre-DMA data-synchronization barrier (default).
7. Starts DMA and the timer.
8. Waits for completion using WFE (default).
9. Stops the PWM channel.
10. Reports DMA errors through `Error_Handler()` if enabled.

### Timing

| LEDs | Slots at reset=80 | Wire time |
|---:|---:|---:|
| 1 | 104 | 130 µs |
| 2 | 128 | 160 µs |
| 3 | 152 | 190 µs |
| 4 | 176 | 220 µs |

`wire time = slots * 1.25 µs`, plus any optional delay your application adds.

### Errors and blocking

- With no timeout, a missing DMA IRQ or stalled DMA can block forever.
- `WS2812_SEND_TIMEOUT_MARGIN_MS` enables a frame-derived timeout using `HAL_GetTick()`.
- Timeout requires a running tick and a wake source.
- DMA/PWM start errors call `Error_Handler()` and return without starting the wait if the handler returns.
- The safe profile optionally cleans up an armed DMA after PWM start failure.

### Notes

- An unchanged frame is still transmitted. Only re-encoding is skipped.
- `Send()` is not safe from an ISR, from two threads, or concurrently with setters.
- Do not call `WS2812_Init(count)` while Send is active.
- Keep TIM3 dedicated. Other channels or update-DMA users can corrupt the frame.
- The DMA completion callback must run for Send to return.

### See also

[`WS2812_SetLED`](#ws2812_setled) · [Hardware interrupts](HARDWARE.md#interrupt-routing) · [Troubleshooting](TROUBLESHOOTING.md#send-never-returns)

---

## `WS2812_InitDefault`

```c
void WS2812_InitDefault(void);
```

### Description

Legacy compatibility helper. Calls:

```c
WS2812_Init((uint16_t)WS2812_LED_COUNT);
```

It exists only when `WS2812_ENABLE_LEGACY_INIT != 0`.

### Parameters

None.

### Returns

None.

### Example

```c
/* Old source called WS2812_Init() with no arguments. */
WS2812_InitDefault();
```

### Notes

- New code should use `WS2812_Init(count)`.
- `WS2812_LED_COUNT` is deprecated as an alias for `WS2812_MAX_LEDS`.
- In a fixed-count build, `WS2812_LED_COUNT` defaults to the fixed count.
- Balanced, Fastest and Smallest profiles disable this helper by default.
- Recompile/update old zero-argument call sites; `WS2812_Init()` is not overloaded in C.

### See also

[Migration](MIGRATION.md) · [Legacy configuration](CONFIGURATION.md#legacy-api)

---

## `HueToRGB`

```c
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
```

### Description

Optional convenience conversion from a 256-step hue wheel to RGB.

### Syntax

```c
HueToRGB(hue, &red, &green, &blue);
```

### Parameters

| Parameter | Type | Meaning |
|---|---|---|
| `h` | `uint8_t` | Hue 0..255 |
| `r` | `uint8_t *` | Destination for red, must not be NULL |
| `g` | `uint8_t *` | Destination for green, must not be NULL |
| `b` | `uint8_t *` | Destination for blue, must not be NULL |

### Returns

None. Results are written through the three pointers.

### Colour points

| Hue | Approximate colour |
|---:|---|
| 0 | Red |
| 85 | Green |
| 170 | Blue |
| 255 | Back near red |

### Example

```c
uint8_t red;
uint8_t green;
uint8_t blue;

HueToRGB(85, &red, &green, &blue);
WS2812_SetLED(0, red, green, blue);
WS2812_Send();
```

### Notes

- Available only when `WS2812_ENABLE_HUETORGB != 0`.
- This is a simple hue ramp, not a perceptual HSV model and not gamma-corrected.
- Null pointers are not checked; passing NULL is undefined behaviour.
- Balanced, Fastest and Smallest disable the function by default to save flash.
- Enable with `-DWS2812_ENABLE_HUETORGB=1` if using those profiles.

### See also

[Rainbow example](EXAMPLES.md#rainbow) · [`WS2812_Example1`](#ws2812_example1)

---

## `WS2812_Example1`

```c
void WS2812_Example1(void);
```

### Description

Optional legacy demonstration step. It sets one or two LEDs from a rotating hue, sends the frame, increments the hue and delays.

### Behaviour

- LED0: current hue.
- LED1: current hue + 128, only when active count is greater than 1.
- Sends the frame.
- Increments the hue.
- Waits `50 / WS2812_Example1_SPEED` ms. Default speed 10 gives 5 ms.

This function does not animate an entire strip. It is a compatibility/demo helper, not a general effect engine.

### Parameters

None.

### Returns

None.

### Example

```c
WS2812_Init(2);

while (1)
{
    WS2812_Example1();
}
```

### Notes

- Available only with `WS2812_ENABLE_HUETORGB`.
- Uses `HAL_Delay()`, so it blocks longer than the LED frame itself.
- Inactive when no Init has selected a count.
- Balanced, Fastest and Smallest omit it by default.

### See also

[`HueToRGB`](#huetorgb) · [Examples](EXAMPLES.md)

---

## Lifecycle and state

| State | After Init | After SetLED | After SetBrightness | After Send |
|---|---|---|---|---|
| Active timer/DMA | Compile defaults, or runtime arguments in handle mode | Unchanged | Unchanged | Unchanged |
| Active count | Set from argument | Unchanged | Unchanged | Unchanged |
| Cached RGB | Preserved from previous calls | Updated if index valid | Unchanged | Unchanged |
| Cached brightness | All set to 255 | Unchanged | Updated if index valid | Unchanged |
| Frame dirty | Forced to 1 | Set to 1 on change | Set to 1 on change | Cleared after encoding |
| Reset tail | Cleared | Unchanged | Unchanged | Unchanged |
| DMA/timer | Configured/stopped | Unchanged | Unchanged | Started then stopped |

The backing arrays always have `WS2812_MAX_LEDS` capacity. Changing the active count changes which entries are transmitted and accepted by setters.

---

## Error handling

The library uses `Error_Handler()` for configuration and hardware failures, matching STM32CubeMX projects.

Typical error sources:

- Invalid LED count
- Invalid timer mode/clock/ARR/PSC/channel/preload/duty
- Foreign TIM3 channel active
- NULL or wrong timer handle
- DMA initialization/start failure
- PWM start failure
- DMA transfer error
- Enabled timeout expiry

`Error_Handler()` should normally be fatal. The driver has been audited to return safely if the handler returns, but returning handlers are application-defined and may leave hardware in a stopped/partially configured state depending on the profile.

The driver never silently accepts an invalid active count in a normal build. Fixed-count builds are stricter: only the selected fixed count is accepted.

[Back to top](#contents)

---

## Threading and interrupts

`WS2812_Send()` is a **single-owner blocking API**.

- Call it from one thread context, not an ISR.
- Do not call setters from another thread while Send is encoding or transmitting.
- Do not call Init during Send.
- Keep the DMA IRQ and TIM3 exclusively routed to this driver.
- Interrupts must be enabled while waiting unless the application uses a polling configuration and manages the wait itself.
- Busy guard rejects same-context re-entry, not a true cross-thread race.

If the application needs asynchronous operation, add an application-level state machine that calls this blocking `Send()` from one owner context.

[Back to top](#contents)

---

## Versioning

| Macro | Current value | Meaning |
|---|---:|---|
| `WS2812_API_VERSION` | 3 | Runtime-count and optional runtime-handle API |
| `WS2812_MAX_LEDS` | 16 default | Static capacity |
| `WS2812_LED_COUNT` | Deprecated alias | Legacy capacity/count alias |
| `WS2812_FIXED_LED_COUNT` | 0 default | Optional compile-time count specialization |

Compatibility summary:

- C99 project using STM32 HAL
- C++ translation units supported through `extern "C"` declarations
- GCC 14.3.1 and 13.3.1 compile cleanly with `-Wall -Wextra -Werror`
- STM32C031 and STM32G071 timer/DMA mappings tested in the verification matrix
- No Arduino framework dependency

---

Next: [Configuration](CONFIGURATION.md) · [Examples](EXAMPLES.md) · [Troubleshooting](TROUBLESHOOTING.md)
