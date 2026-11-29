# API reference

Include the driver header:

```c
#include "ws2812.h"
```

The API is plain C. The default build uses compile-time timer and DMA macros; `WS2812_InitWithHandles()` is an optional runtime alternative.

## Function summary

```c
void WS2812_Init(uint16_t led_count);
uint16_t WS2812_GetLedCount(void);
void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
void WS2812_SetBrightness(uint8_t led, uint8_t brightness);
void WS2812_Send(void);
```

Optional:

```c
void WS2812_InitDefault(void);                    /* WS2812_ENABLE_LEGACY_INIT != 0 */
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
void WS2812_Example1(void);                       /* WS2812_ENABLE_HUETORGB != 0 */

#if WS2812_ENABLE_RUNTIME_HANDLES
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
#endif

#if WS2812_ENABLE_SPI_FALLBACK
void WS2812_InitSPI(uint16_t led_count);
HAL_StatusTypeDef WS2812_SendSPI(SPI_HandleTypeDef *spi);
#endif
```

## `WS2812_Init`

```c
void WS2812_Init(uint16_t led_count);
```

Configures the driver for the active chain length and prepares the timer/DMA path.

**Parameters**

| Name | Range | Description |
|---|---|---|
| `led_count` | 1..`WS2812_MAX_LEDS` | Number of LEDs transmitted |

**Returns:** none.

**State changes**

- Cached RGB values are preserved.
- All cached brightness values are reset to 255.
- The active reset window is cleared.
- The next `Send()` re-encodes the frame.

Invalid counts, invalid timer configuration and exclusive-resource conflicts call `Error_Handler()`.

In a runtime-handle build, call `WS2812_InitWithHandles()` first. A later `WS2812_Init(count)` keeps the selected handles.

## `WS2812_InitWithHandles`

```c
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
```

Compiled when `WS2812_ENABLE_RUNTIME_HANDLES=1`. Selects application-owned handles instead of the compile-time defaults.

**Parameters**

| Name | Description |
|---|---|
| `timer` | Initialized PWM timer handle |
| `channel` | `TIM_CHANNEL_1` to `TIM_CHANNEL_4` |
| `dma` | DMA handle configured for the selected timer’s update request |
| `led_count` | 1..`WS2812_MAX_LEDS` |

**Returns:** none.

The application must configure the timer, GPIO alternate function, DMA channel, DMA clock and IRQ before calling this function. It does not call `HAL_DMA_Init`, `HAL_GPIO_Init`, enable the DMA clock or configure NVIC.

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

Call only while the driver is idle. Null handles, an invalid channel or an invalid count call `Error_Handler()`.

## `WS2812_GetLedCount`

```c
uint16_t WS2812_GetLedCount(void);
```

Returns the active LED count, or 0 before initialization. This function does not access hardware.

## `WS2812_SetLED`

```c
void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
```

Stores one colour in the cached frame. It does not transmit.

Arguments are red, green and blue. The driver converts them to the green, red, blue order used by WS2812B.

```c
WS2812_Init(4);
WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 255, 0);
WS2812_SetLED(2, 0, 0, 255);
WS2812_SetLED(3, 255, 255, 255);
WS2812_Send();
```

Indices outside the active count are ignored. RGBW and white-channel pixels are not supported.

## `WS2812_SetBrightness`

```c
void WS2812_SetBrightness(uint8_t led, uint8_t brightness);
```

Stores a per-LED brightness value. It is applied when the frame is encoded:

```text
output = (colour * (brightness + 1)) >> 8
```

Brightness 0 is off; 255 is full output. There is no gamma correction and no global brightness layer.

```c
WS2812_SetLED(0, 0, 64, 255);
WS2812_SetBrightness(0, 128);
WS2812_Send();
```

`WS2812_Init()` resets brightness values to 255. Out-of-range indices are ignored.

## `WS2812_Send`

```c
void WS2812_Send(void);
```

Transmits one complete frame: leading slots, 24 GRB bits per active LED, then reset slots.

`Send()` blocks until DMA completes and the timer channel is stopped. It must be called from one application context, not an ISR or multiple threads. Another caller must not modify the cached frame while it runs.

By default, an unchanged frame is still transmitted but not re-encoded. `WS2812_ENABLE_DIRTY_SKIP=0` disables that optimization.

A missing DMA interrupt can block indefinitely unless `WS2812_SEND_TIMEOUT_MARGIN_MS` is configured.

## `WS2812_InitSPI`

```c
void WS2812_InitSPI(uint16_t led_count);
```

Available when `WS2812_ENABLE_SPI_FALLBACK=1`.

Initializes the shared cached frame for the blocking SPI transport. It validates the count, resets all brightness values to 255, selects the active count, and preserves cached RGB values. It does not configure or touch the timer, DMA, GPIO or SPI peripheral.

Use this when the application will call `WS2812_SendSPI()` instead of `WS2812_Send()`.

## `WS2812_SendSPI`

```c
HAL_StatusTypeDef WS2812_SendSPI(SPI_HandleTypeDef *spi);
```

Available when `WS2812_ENABLE_SPI_FALLBACK=1`.

Encodes the cached frame into SPI bits and calls the blocking `HAL_SPI_Transmit()` function. This transport avoids timer interrupts and DMA; at 800 kHz a per-bit timer interrupt leaves only 10 CPU cycles per slot on an 8 MHz Cortex-M0+.

SPI configuration:

| Setting | Value |
|---|---|
| Master | Yes |
| Data size | 8-bit |
| Bit order | MSB first |
| Mode | CPOL=0, CPHA=0 |
| Clock | 2.4 MHz |
| DMA | Not used |

Encoding:

```text
WS2812B zero -> 100
WS2812B one  -> 110
```

Connect MOSI to the LED data input. SCK is not used by the LED. The trailing reset slots and leading slots are encoded as zero SPI bits, so the full timing is preserved in the SPI byte stream.

Returns `HAL_OK` on a successful SPI transfer. Returns `HAL_ERROR` for a null SPI handle or when the driver has no active frame. Returns `HAL_BUSY` if a DMA frame is in progress when the busy guard is enabled. Other HAL SPI status values are passed through.

The transfer blocks for the frame duration. It does not use timer DMA, timer interrupts or the DMA IRQ. Do not call it concurrently with `WS2812_Send()`.

The transports share cached RGB/brightness state but not hardware setup. After `WS2812_InitSPI()`, use the SPI calls. Before returning to `WS2812_Send()`, initialize the timer/DMA path with `WS2812_Init(count)`.

## `WS2812_InitDefault`

```c
void WS2812_InitDefault(void);
```

Legacy helper equivalent to:

```c
WS2812_Init(WS2812_LED_COUNT);
```

Available when `WS2812_ENABLE_LEGACY_INIT != 0`. New code should call `WS2812_Init(count)`.

## `HueToRGB`

```c
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
```

Converts a 0..255 hue value to RGB and writes the result through the three pointers. The pointers must be valid.

Available when `WS2812_ENABLE_HUETORGB != 0`. Balanced, Fastest and Smallest disable it by default.

## `WS2812_Example1`

```c
void WS2812_Example1(void);
```

Legacy demo helper. It sets LED0 from a rotating hue, optionally LED1, sends a frame, advances the hue and delays.

The delay is `50 / WS2812_Example1_SPEED` milliseconds. Available with `WS2812_ENABLE_HUETORGB`.

## State model

| Event | RGB cache | Brightness cache | Active count | Reset tail |
|---|---|---|---|---|
| `Init(count)` | Preserved | Set to 255 | Updated | Cleared |
| `SetLED()` | Updated | Unchanged | Unchanged | Unchanged |
| `SetBrightness()` | Unchanged | Updated | Unchanged | Unchanged |
| `Send()` | Unchanged | Unchanged | Unchanged | Unchanged |
| `InitSPI(count)` | Preserved | Set to 255 | Updated | Not used |
| `SendSPI()` | Unchanged | Unchanged | Unchanged | Not used |

`WS2812_InitSPI()` applies the same cached-frame state changes as `WS2812_Init()` but does not initialize timer or DMA hardware. `WS2812_SendSPI()` does not modify the cached frame.

## Error handling

Configuration and hardware failures call the project's `Error_Handler()`. This includes invalid counts, invalid timer settings, DMA/PWM failures and active conflicting timer resources.

The driver returns without continuing if `Error_Handler()` returns, but STM32 projects normally implement it as a permanent trap.

## Concurrency

- Keep the selected timer and DMA channel owned by this driver.
- Do not call `Send()` from an interrupt.
- Do not call `Init()` during `Send()`.
- Do not update cached colours from another context during `Send()` or `SendSPI()`.
- Do not mix `Send()` and `SendSPI()` concurrently.
- Enable the DMA IRQ and wake source needed by the DMA frame wait.

## Version

`WS2812_API_VERSION` is 4 for runtime counts, optional runtime handles and the optional SPI no-DMA transport.
