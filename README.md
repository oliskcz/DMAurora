# DMAurora

A WS2812B driver for STM32C0 and STM32G0. It uses a timer channel and DMA to generate the LED waveform without bit-banging or per-bit interrupts.

The driver supports a runtime LED count and optional application-supplied timer/DMA handles.

## Supported hardware

| MCU | Timer setup | DMA |
|---|---|---|
| STM32C031 | TIM3 CH3, 8 MHz, PSC=0, ARR=9, compares 3/6 | DMA1 Channel1 |
| STM32G071 | TIM3 CH4, 64 MHz, PSC=0, ARR=79, compares 24/48 | `hdma_tim3_up`, Channel1 or Channel7 |
| Other timer | Runtime handle, 800 kHz PWM | Timer update request |

The default builds use TIM3. A runtime-handle build can use another compatible PWM timer.

## Required timer setup

Configure the timer before calling `WS2812_Init()`.

| Setting | Required value |
|---|---|
| Instance | TIM3 by default |
| Channel | CH1–CH4; CH3 is the default, CH4 is used by the G0 project |
| Counter mode | Edge-aligned, up |
| Clock source | Internal clock |
| Prescaler / ARR | Any pair producing 800 kHz |
| PWM mode | PWM mode 1 |
| Output polarity | Active high |
| Compare preload | Enabled |
| Fast mode | Disabled |
| OCxREF clear | Disabled |
| Slave mode | Disabled |
| External clock | Disabled |
| One-pulse mode | Disabled |
| Update disable | Disabled |

The slot rate is:

```text
timer_clock / ((PSC + 1) * (ARR + 1)) = 800 kHz
```

Common values:

| Timer clock | PSC | ARR | Compare for 0 | Compare for 1 |
|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 3 | 6 |
| 48 MHz | 0 | 59 | 18 | 36 |
| 64 MHz | 0 | 79 | 24 | 48 |

The selected timer belongs exclusively to the driver. Do not use another channel, the update DMA, or the counter/ARR/PSC/EGR registers from other code.

## Required DMA setup

The DMA request is the timer **update** event.

| Setting | Required value |
|---|---|
| Direction | Memory to peripheral |
| Request | Timer update (`DMA_REQUEST_TIM3_UP` by default) |
| Peripheral increment | Disabled |
| Memory increment | Enabled |
| Peripheral size | Halfword |
| Memory size | Halfword, or byte with `WS2812_USE_BYTE_DMA=1` |
| Mode | Normal |
| Priority | High recommended |
| Interrupt | Enabled |

### DMA mapping

| MCU | Handle | Instance | IRQ |
|---|---|---|---|
| C0 | `hdma_tim3_ch3` | `DMA1_Channel1` | `DMA1_Channel1_IRQn` |
| G0 | `hdma_tim3_up` | `DMA1_Channel1` | `DMA1_Channel1_IRQn` |
| G0 | `hdma_tim3_up` | `DMA1_Channel7` | `DMA1_Ch4_7_DMAMUX1_OVR_IRQn` |

STM32G0 has no `DMA1_Channel7_IRQn`.

### Interrupt handler

C0 / G0 Channel1:

```c
void DMA1_Channel1_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_ch3);   /* hdma_tim3_up on G0 */
}
```

G0 Channel7:

```c
void DMA1_Ch4_7_DMAMUX1_OVR_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_up);
}
```

`HAL_DMA_IRQHandler()` must receive the same handle selected by `WS2812_DMA_HANDLE`.

## Installation

1. Copy `ws2812.c` and `ws2812.h` into the project, for example under `Drivers/WS2812B/`.
2. Add that directory to the include path.
3. Configure the timer, DMA, GPIO alternate function and interrupt as described above.
4. Add the build definitions for the board.
5. Call `WS2812_Init(count)` after the generated `MX_*_Init()` functions.

## Build configuration

The driver defaults are 48 MHz, ARR=59 and compares 18/36. Override them for the actual timer.

STM32C031, 8 MHz:

```text
WS2812_PROFILE_BALANCED
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

STM32G071, 64 MHz:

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

For G0 DMA1 Channel7, replace the last two lines with:

```text
WS2812_DMA_INSTANCE=DMA1_Channel7
WS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn
```

`WS2812_PROFILE_BALANCED` expects CubeMX/MSP to configure GPIO, DMA and the DMA IRQ. It disables timing validation.

For first hardware bring-up, omit the profile macro. The safe default validates the timer and initializes GPIO and DMA.

## Usage

```c
#include "ws2812.h"

WS2812_Init(1);
WS2812_SetLED(0, 0, 64, 255);
WS2812_Send();
```

The API takes RGB; the wire order is GRB. For more LEDs:

```c
WS2812_Init(4);
WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 255, 0);
WS2812_SetLED(2, 0, 0, 255);
WS2812_SetLED(3, 255, 255, 0);
WS2812_Send();
```

`Init()` preserves cached RGB, resets every brightness to 255, and clears the active reset tail.

## Library settings

All values below are compile-time macros unless noted otherwise. The complete list is in [Configuration](docs/CONFIGURATION.md).

### Capacity and timing

| Macro | Default | Effect |
|---|---:|---|
| `WS2812_MAX_LEDS` | 16 | Maximum runtime LED count and static buffer capacity |
| `WS2812_FIXED_LED_COUNT` | 0 | Optional fixed count; other counts are rejected |
| `WS2812_PWM_HIGH_0` | 18 | Compare value for a 0 bit |
| `WS2812_PWM_HIGH_1` | 36 | Compare value for a 1 bit |
| `WS2812_RESET_SLOTS` | 80 | Low slots after the data; minimum 44 |
| `WS2812_LEADING_SLOTS` | 0 | Low slots before the data; even in halfword mode |
| `WS2812_LED_COUNT` | alias | Deprecated legacy capacity/count |

### Timer, DMA and GPIO mapping

| Macro | Default |
|---|---|
| `WS2812_TIM_HANDLE` | `htim3` |
| `WS2812_TIM_CHANNEL` | `TIM_CHANNEL_3` |
| `WS2812_DMA_HANDLE` | `hdma_tim3_ch3` |
| `WS2812_DMA_INSTANCE` | `DMA1_Channel1` |
| `WS2812_DMA_IRQ` | `DMA1_Channel1_IRQn` |
| `WS2812_DMA_REQUEST` | `DMA_REQUEST_TIM3_UP` |
| `WS2812_DMA_PRIORITY` | `DMA_PRIORITY_HIGH` |
| `WS2812_GPIO_PORT` | `WS2812B_GPIO_Port` |
| `WS2812_GPIO_PIN` | `WS2812B_Pin` |
| `WS2812_GPIO_AF` | `GPIO_AF1_TIM3` |

### Driver behavior

| Macro | Default | Effect |
|---|---:|---|
| `WS2812_USE_BYTE_DMA` | 0 | Byte memory to halfword peripheral DMA |
| `WS2812_VALIDATE_TIMING` | 1 | Check timer registers and duty at Init |
| `WS2812_REQUIRE_EXCLUSIVE_TIM3` | 1 | Reject other timer channels/update-DMA users |
| `WS2812_SAFE_RESTART` | 1 | Reset timer/DMA state before each frame |
| `WS2812_USE_DIRECT_TIM_START` | 0 | Bypass HAL start/stop |
| `WS2812_ENABLE_BUSY_GUARD` | 1 | Reject re-entrant Send |
| `WS2812_ENABLE_DMA_ERROR_HANDLER` | 1 | Report DMA transfer errors |
| `WS2812_WAIT_EVENT` | 1 | Sleep with WFE while waiting |
| `WS2812_SEND_TIMEOUT_MARGIN_MS` | 0 | Optional wait timeout |
| `WS2812_ENABLE_DIRTY_SKIP` | 1 | Do not re-encode an unchanged frame |
| `WS2812_ENABLE_SETTER_COMPARE` | 1 | Equal setter values leave the frame clean |
| `WS2812_ENABLE_DSB` | 1 | DSB before arming DMA |
| `WS2812_ENABLE_HUETORGB` | 1 | Compile `HueToRGB()` and the demo |
| `WS2812_ENABLE_LEGACY_INIT` | 1 | Compile `WS2812_InitDefault()` |
| `WS2812_ENABLE_RUNTIME_HANDLES` | 0 | Compile the runtime timer/DMA API |

### Initialization ownership

The safe profile initializes GPIO, DMA configuration, DMA clock and NVIC. Low-overhead profiles expect CubeMX/MSP to do it.

| Macro | Safe default | Low-overhead default |
|---|---:|---:|
| `WS2812_INIT_GPIO` | 1 | 0 in Balanced/Fastest/Smallest |
| `WS2812_INIT_DMA_CONFIG` | 1 | 0 |
| `WS2812_INIT_DMA_CLOCK` | 1 | 0 |
| `WS2812_INIT_DMA_IRQ` | 1 | 0 |

### Profiles

| Profile | Timer start | MAX | Validation | GPIO/DMA setup | Hue/legacy |
|---|---|---:|---|---|---|
| Safe default | HAL | 16 | Yes | Driver | Yes |
| `COMPACT` | Direct | 8 | Yes | GPIO only | Yes |
| `BALANCED` | HAL | 8 | No | MSP | No |
| `FASTEST` | Direct | 8 | No | MSP | No |
| `SMALLEST` | Direct | 8 | No | MSP | No |

### Advanced encoder settings

| Macro | Default | Effect |
|---|---:|---|
| `WS2812_ENCODER_NIBBLE_LUT` | 0 | Packed nibble table, larger but faster |
| `WS2812_ENCODER_UNROLL` | 0 | Unroll three colour iterations |
| `WS2812_ENCODER_FRAME` | 2 safe / 0 profiles | Outer encoder loop layout |
| `WS2812_INIT_CLEAR_UNROLL` | 2 safe / 1 profiles | Init reset-clear loop layout |
| `WS2812_CHECK_DMA_CALLBACK` | 1 | Validate callback handle identity |
| `WS2812_START_FAILURE_CLEANUP` | 1 | Abort DMA after PWM start failure |
| `WS2812_ASSUME_INITIALIZED` | 0 | Remove the pre-Init Send guard |

`WS2812_ASSUME_INITIALIZED` with a runtime count and the frame encoder is rejected at compile time.

## Runtime timer and DMA handles

Enable:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

Then pass initialized application objects:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

`InitWithHandles()` does not configure GPIO, DMA registers, clocks or NVIC. The application must provide the timer, GPIO AF, DMA update request, DMA clock and IRQ.

After handle selection, count changes keep the same handles:

```c
WS2812_Init(4);
```

In a runtime-handle build, `WS2812_Init(count)` before `InitWithHandles()` reports an error.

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

See [API Reference](docs/API.md) for parameters and state changes.

## Examples

| Example | Description |
|---|---|
| [One LED](examples/01_one_led/one_led.c) | RGB colour cycle |
| [Multi LED](examples/02_multi_led/multi_led.c) | Runtime growth from 1 to 4 LEDs |
| [Brightness fade](examples/03_brightness_fade/brightness_fade.c) | Per-LED brightness animation |
| [Rainbow](examples/04_rainbow/rainbow.c) | Hue palette animation |
| [Runtime handles](examples/05_runtime_handles/runtime_handles.c) | Application timer and DMA handles |

See [examples/README.md](examples/README.md) for integration and build settings.

## Performance

GCC 14.3.1, Cortex-M0+, `-Os`. Instructions are for the two-LED animated benchmark and include Init amortized over 100 frames.

| Configuration | Driver text | Driver RAM | Instructions |
|---|---:|---:|---:|
| Safe default, MAX=16 | 1,394 B | 1,017 B | 353.99 |
| Compact, MAX=8 | 1,078 B | 591 B | 322.05 |
| Balanced, MAX=8 | 672 B | 590 B | 263.10 |
| Balanced direct, MAX=4 | 704 B | 378 B | 282.06 |
| Fastest direct, MAX=8 | 804 B | 590 B | 260.10 |

These are emulator measurements, not hardware timing results. See [Performance](docs/PERFORMANCE.md).

## Limitations

- One chain per driver instance.
- Three bytes per LED; RGBW is not supported.
- 800 kHz timing only.
- The selected timer is dedicated to the driver.
- `Send()` is blocking and must not run in an ISR or multiple contexts.
- The DMA interrupt must use the selected handle.
- Low-overhead profiles require CubeMX/MSP configuration.
- No physical-board or oscilloscope validation was performed.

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
