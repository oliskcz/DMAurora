# DMAurora

A WS2812B driver for STM32C0 and STM32G0. It uses a timer channel and DMA to generate the LED waveform without bit-banging or per-bit interrupts.

The active LED count is set at runtime with `WS2812_Init(count)`. The compile-time timer, channel and DMA defaults can also be replaced with application-owned handles.

## Supported hardware

| MCU | Timer | DMA |
|---|---|---|
| STM32C031 | TIM3 CH3, 8 MHz, ARR=9, compares 3/6 | DMA1 Channel1 |
| STM32G071 | TIM3 CH4, 64 MHz, ARR=79, compares 24/48 | `hdma_tim3_up`, Channel1 or Channel7 |
| Generic | TIM3 CH1–CH4, 800 kHz slot rate | TIM3 update request |

The driver requires an STM32 HAL project. TIM3 is the default timer; runtime handles can use another compatible timer.

## Installation

1. Copy `ws2812.c` and `ws2812.h` into the project, for example under `Drivers/WS2812B/`.
2. Add that directory to the compiler include path.
3. Configure the timer channel as PWM mode 1, active high, with compare preload enabled.
4. Configure a DMA channel for the timer **update** request.
5. Route the DMA interrupt to `HAL_DMA_IRQHandler()`.
6. Call `WS2812_Init(count)` after the generated `MX_*_Init()` functions.

See [Getting Started](docs/GETTING_STARTED.md) for CubeMX settings and interrupt handlers.

## Usage

```c
#include "ws2812.h"

WS2812_Init(1);
WS2812_SetLED(0, 0, 64, 255);
WS2812_Send();
```

Colours use RGB order in the API and are encoded as GRB on the wire. `Send()` blocks until the frame has been transmitted; one LED with 80 reset slots takes about 130 µs.

For more LEDs, keep the capacity in `WS2812_MAX_LEDS` and change the active count:

```c
WS2812_Init(4);
WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 255, 0);
WS2812_SetLED(2, 0, 0, 255);
WS2812_SetLED(3, 255, 255, 0);
WS2812_Send();
```

`Init()` preserves cached RGB values, resets every brightness to 255, and clears the active reset tail.

## Build configuration

The defaults are 48 MHz, ARR=59 and compares 18/36. Set the values used by your board.

STM32C0:

```text
WS2812_PROFILE_BALANCED
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

STM32G0:

```text
WS2812_PROFILE_BALANCED
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=24
WS2812_PWM_HIGH_1=48
WS2812_TIM_CHANNEL=TIM_CHANNEL_4
WS2812_DMA_HANDLE=hdma_tim3_up
WS2812_DMA_INSTANCE=DMA1_Channel1
WS2812_DMA_IRQ=DMA1_Channel1_IRQn
```

For G0 DMA1 Channel7 use:

```text
WS2812_DMA_INSTANCE=DMA1_Channel7
WS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn
```

`WS2812_PROFILE_BALANCED` reuses the GPIO and DMA configuration from CubeMX and disables timing validation. For first hardware bring-up, omit the profile macro to use the safe default, which validates the timer and initializes GPIO/DMA itself.

Available profiles:

| Macro | Use |
|---|---|
| *none* | Safe default; validation, recovery, Hue and legacy helpers enabled |
| `WS2812_PROFILE_COMPACT` | Direct start, MAX=8, timing validation retained |
| `WS2812_PROFILE_BALANCED` | HAL start, MAX=8, pair encoder |
| `WS2812_PROFILE_FASTEST` | Direct start and nibble encoder |
| `WS2812_PROFILE_SMALLEST` | Direct start, pair encoder, minimum profile text |

See [Configuration](docs/CONFIGURATION.md) for every option and profile setting.

## Runtime timer and DMA handles

Set:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

Then pass the initialized application handles:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

After the handles are selected, `WS2812_Init(count)` keeps them and changes only the active count. `InitWithHandles()` does not configure GPIO, DMA registers, clocks or NVIC; those must already be set up by CubeMX/MSP.

## API

```c
void WS2812_Init(uint16_t led_count);
uint16_t WS2812_GetLedCount(void);
void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
void WS2812_SetBrightness(uint8_t led, uint8_t brightness);
void WS2812_Send(void);
```

Optional:

```c
void WS2812_InitDefault(void);                    /* WS2812_ENABLE_LEGACY_INIT */
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
void WS2812_Example1(void);                       /* WS2812_ENABLE_HUETORGB */

#if WS2812_ENABLE_RUNTIME_HANDLES
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
#endif
```

The full function reference is in [docs/API.md](docs/API.md).

## Examples

| Example | Description |
|---|---|
| [One LED](examples/01_one_led/one_led.c) | RGB colour cycle |
| [Multi LED](examples/02_multi_led/multi_led.c) | Runtime count growth from 1 to 4 LEDs |
| [Brightness fade](examples/03_brightness_fade/brightness_fade.c) | Per-LED brightness animation |
| [Rainbow](examples/04_rainbow/rainbow.c) | Hue palette animation |
| [Runtime handles](examples/05_runtime_handles/runtime_handles.c) | Application-supplied timer and DMA |

Each example provides `start()` and `poll()` functions. See [examples/README.md](examples/README.md) for integration and build settings.

## Performance

Measurements from GCC 14.3.1, Cortex-M0+, `-Os`. Instruction counts are for the two-LED animated benchmark and include one-time Init amortized over 100 frames.

| Configuration | Driver text | Driver RAM | Driver instructions |
|---|---:|---:|---:|
| Safe default, MAX=16 | 1,394 B | 1,017 B | 353.99 |
| Compact, MAX=8 | 1,078 B | 591 B | 322.05 |
| Balanced, MAX=8 | 672 B | 590 B | 263.10 |
| Balanced direct, MAX=4 | 704 B | 378 B | 282.06 |
| Fastest direct, MAX=8 | 804 B | 590 B | 260.10 |

These are compiler and emulator measurements, not CPU frame-time or hardware timing guarantees. Details and the complete test matrix are in [docs/PERFORMANCE.md](docs/PERFORMANCE.md) and [OPTIMIZATION.md](OPTIMIZATION.md).

## Limitations

- One LED chain per driver instance.
- Three bytes per LED; RGBW is not supported.
- 800 kHz timing only.
- The selected timer is dedicated to this driver.
- `Send()` is blocking and must be called from one context, not an ISR.
- The DMA interrupt must be enabled and pass the correct handle to `HAL_DMA_IRQHandler()`.
- Low-overhead profiles require CubeMX/MSP to configure GPIO, DMA and the IRQ.
- No physical-board or oscilloscope validation has been performed in this repository.

## Documentation

- [Getting Started](docs/GETTING_STARTED.md)
- [API Reference](docs/API.md)
- [Configuration](docs/CONFIGURATION.md)
- [Hardware Setup](docs/HARDWARE.md)
- [Examples](docs/EXAMPLES.md)
- [Performance](docs/PERFORMANCE.md)
- [Migration](docs/MIGRATION.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)

## License

MIT. See [LICENSE](LICENSE).
