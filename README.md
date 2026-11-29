# DMAurora

A generic WS2812B library for STM32 microcontrollers. The standard path uses one timer channel and DMA. An optional blocking SPI path supports systems without DMA. The driver is written in C99 for STM32 HAL projects and is not an Arduino library.

STM32C0 and STM32G0 are the configurations tested in this repository. Other STM32 families can use the same driver with the timer, DMA and GPIO setup for their device.

- 800 kHz WS2812B output
- Runtime LED count
- Per-LED brightness
- Optional application-owned timer and DMA handles
- No heap and no dynamic allocation
- GRB wire order generated from the RGB API

## STM32 compatibility and tested configurations

| Item | Supported |
|---|---|
| MCU family | STM32 with STM32 HAL |
| Tested configurations | STM32C031 and STM32G071 |
| Framework | STM32 HAL, not Arduino |
| Timer | TIM3 by default; another PWM timer through runtime handles |
| DMA | Timer update request for the standard path |
| No-DMA transport | Optional blocking SPI fallback |
| Compiler | C99; tested with GCC 13.3.1 and 14.3.1 |
| LEDs | WS2812B-compatible, 3 bytes per pixel, 800 kHz |

The tested C0 configuration uses TIM3 CH3. The tested G0 configuration uses TIM3 CH4. Both use a timer update DMA channel. Other STM32 families require the corresponding timer, DMA, GPIO alternate function and interrupt setup.

## Installation

### Get the source

Clone or download the repository:

```sh
git clone https://github.com/oliskcz/DMAurora.git
```

Then copy these two files into the STM32 project:

```text
ws2812.c
ws2812.h
```

A common location is:

```text
Drivers/WS2812B/ws2812.c
Drivers/WS2812B/ws2812.h
```

### STM32CubeIDE

1. Copy the `Drivers/WS2812B` folder into the project.
2. Refresh the project so CubeIDE sees the files.
3. Add `Drivers/WS2812B` to **C/C++ Build → Settings → MCU GCC Compiler → Include paths**.
4. Make sure `ws2812.c` is compiled. If the folder is excluded from build, include the source file or enable the folder.
5. Add the project compile definitions under **Project → Properties → C/C++ Build → Settings → MCU GCC Compiler → Preprocessor**.
6. Include `main.h` before `ws2812.h`, or rely on the generated `main.h` already included by the project.

### Other build systems

Add `ws2812.c` to the application sources and add the directory containing `ws2812.h` to the include path. No additional source dependency is required beyond the STM32 HAL.

### Generated GPIO labels

The default configuration uses the CubeMX labels:

```c
WS2812B_GPIO_Port
WS2812B_Pin
GPIO_AF1_TIM3
```

If the generated labels differ, override:

```text
WS2812_GPIO_PORT=<port>
WS2812_GPIO_PIN=<pin>
WS2812_GPIO_AF=<alternate function>
```

Low-overhead profiles do not use these macros because CubeMX MSP configures the pin.

## Quick start

The following sequence is for a first LED test.

### 1. Configure TIM3

| Setting | Required value |
|---|---|
| Mode | PWM Generation, CH1–CH4 |
| Counter | Edge-aligned, up |
| Clock | Internal clock |
| PWM mode | PWM mode 1 |
| Polarity | Active high |
| Compare preload | Enabled |
| Fast mode | Disabled |
| OCxREF clear | Disabled |
| Slave mode | Disabled |
| External clock | Disabled |
| One-pulse mode | Disabled |
| Update disable | Disabled |

The timer must produce 800 kHz:

```text
timer_clock / ((PSC + 1) * (ARR + 1)) = 800000
```

| Timer clock | PSC | ARR | `WS2812_PWM_HIGH_0` | `WS2812_PWM_HIGH_1` |
|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 3 | 6 |
| 48 MHz | 0 | 59 | 18 | 36 |
| 64 MHz | 0 | 79 | 24 | 48 |

### 2. Configure the timer update DMA

Use the timer **update** request. Do not use a compare-channel DMA request.

| Setting | Required value |
|---|---|
| Direction | Memory to peripheral |
| Request | `DMA_REQUEST_TIM3_UP` |
| Peripheral increment | Disabled |
| Memory increment | Enabled |
| Peripheral size | Halfword |
| Memory size | Halfword, or byte with `WS2812_USE_BYTE_DMA=1` |
| Mode | Normal |
| Interrupt | Enabled |

DMA mapping:

| MCU | Handle | DMA instance | IRQ |
|---|---|---|---|
| C0 | `hdma_tim3_ch3` | `DMA1_Channel1` | `DMA1_Channel1_IRQn` |
| G0 | `hdma_tim3_up` | `DMA1_Channel1` | `DMA1_Channel1_IRQn` |
| G0 | `hdma_tim3_up` | `DMA1_Channel7` | `DMA1_Ch4_7_DMAMUX1_OVR_IRQn` |

STM32G0 does not have `DMA1_Channel7_IRQn`.

Add the matching interrupt handler:

```c
void DMA1_Channel1_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_ch3);   /* hdma_tim3_up on G0 */
}
```

```c
void DMA1_Ch4_7_DMAMUX1_OVR_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_up);
}
```

The handle passed to `HAL_DMA_IRQHandler()` must match `WS2812_DMA_HANDLE`.

Put the handler in the project’s generated `stm32XX_it.c` (`stm32c0xx_it.c` or `stm32g0xx_it.c` in the tested projects) or call it from the existing vector. Do not define the same IRQ handler twice.

If CubeMX generated a different DMA handle or channel, override all three related macros:

```text
WS2812_DMA_HANDLE=hdma_your_handle
WS2812_DMA_INSTANCE=DMA1_ChannelX
WS2812_DMA_IRQ=Your_DMA_IRQn
```

### 3. Add build definitions

Start with the safe default for hardware bring-up. It validates the timer and initializes GPIO/DMA/IRQ setup.

STM32C031, 8 MHz:

```text
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

STM32G071, 64 MHz:

```text
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=24
WS2812_PWM_HIGH_1=48
WS2812_TIM_CHANNEL=TIM_CHANNEL_4
WS2812_DMA_HANDLE=hdma_tim3_up
WS2812_DMA_INSTANCE=DMA1_Channel1
WS2812_DMA_IRQ=DMA1_Channel1_IRQn
```

The 48 MHz defaults are compares 18/36. Change them when the timer clock differs.

The C0 and G0 blocks above are the tested reference configurations. Other STM32 families follow the same steps with their own timer instance, channel, DMA handle, DMA instance, IRQ and GPIO alternate function.

### 4. Connect the LED

- Connect the timer channel pin to the LED data input.
- Connect the MCU ground to the LED supply ground.
- Power the strip from a supply rated for its current.
- For a 5 V strip driven by a 3.3 V MCU, use a level shifter if the strip’s input threshold requires it.
- Start with one LED at low brightness.

The selected timer channel must appear on the physical data pin through its GPIO alternate function.

### 5. Send the first frame

Call `WS2812_Init()` after all generated initialization functions:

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

    WS2812_Init(1);
    WS2812_SetLED(0, 0, 64, 255);
    WS2812_Send();

    while (1)
    {
    }
}
```

`SetLED()` takes red, green and blue. The driver outputs green, red and blue in WS2812B wire order.

At this point the first LED should light. If it does not, see [Troubleshooting](docs/TROUBLESHOOTING.md).

## Using more LEDs

`WS2812_MAX_LEDS` is the static capacity. `WS2812_Init(count)` selects the active count at runtime:

```c
WS2812_Init(4);

WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 255, 0);
WS2812_SetLED(2, 0, 0, 255);
WS2812_SetLED(3, 255, 255, 0);
WS2812_Send();
```

Count changes are allowed:

```c
WS2812_Init(2);
WS2812_Send();
```

`Init()` preserves cached RGB values, resets every brightness to 255, clears the active reset tail, and forces the next Send to re-encode.

Out-of-range LED indices are ignored.

## Choosing a profile

The first test above uses the safe default. After the timer and DMA are working, select a lower-overhead profile if needed.

| Profile | Start | MAX | Timing validation | GPIO/DMA setup | Hue/legacy |
|---|---|---:|---|---|---|
| Safe default | HAL | 16 | Yes | Driver | Yes |
| `WS2812_PROFILE_COMPACT` | Direct | 8 | Yes | GPIO only | Yes |
| `WS2812_PROFILE_BALANCED` | HAL | 8 | No | CubeMX/MSP | No |
| `WS2812_PROFILE_FASTEST` | Direct | 8 | No | CubeMX/MSP | No |
| `WS2812_PROFILE_SMALLEST` | Direct | 8 | No | CubeMX/MSP | No |

`WS2812_PROFILE_BALANCED` is the normal low-overhead choice. It reuses CubeMX GPIO and DMA setup and disables validation.

A typical C0 configuration after bring-up:

```text
WS2812_PROFILE_BALANCED
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

A typical G0 configuration:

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

If the driver’s initial frame fails only after switching profiles, return to the safe default. The low-overhead profiles assume the CubeMX timer, GPIO and DMA configuration is correct.

## Library settings

These are the main settings that can be changed. All are compile-time macros unless noted otherwise.

### Capacity and data size

| Macro | Default | Description |
|---|---:|---|
| `WS2812_MAX_LEDS` | 16 | Static capacity and maximum runtime count |
| `WS2812_FIXED_LED_COUNT` | 0 | Optional compile-time fixed count |
| `WS2812_LED_COUNT` | alias | Deprecated legacy capacity/count |
| `WS2812_PWM_HIGH_0` | 18 | Compare value for a 0 bit |
| `WS2812_PWM_HIGH_1` | 36 | Compare value for a 1 bit |
| `WS2812_RESET_SLOTS` | 80 | Low reset slots, minimum 44 |
| `WS2812_LEADING_SLOTS` | 0 | Low slots before data, even in halfword mode |
| `WS2812_USE_BYTE_DMA` | 0 | Byte memory to halfword peripheral DMA |

### Timer, DMA and GPIO

| Macro | Default |
|---|---|
| `WS2812_TIM_HANDLE` | `htim3` |
| `WS2812_TIM_CHANNEL` | `TIM_CHANNEL_3` |
| `WS2812_DMA_HANDLE` | `hdma_tim3_ch3` |
| `WS2812_DMA_INSTANCE` | `DMA1_Channel1` |
| `WS2812_DMA_IRQ` | `DMA1_Channel1_IRQn` |
| `WS2812_DMA_REQUEST` | `DMA_REQUEST_TIM3_UP` |
| `WS2812_DMA_PRIORITY` | `DMA_PRIORITY_HIGH` |
| `WS2812_DMA_IRQ_PRIORITY` | 0 |
| `WS2812_DMA_IRQ_SUBPRIORITY` | 0 |
| `WS2812_GPIO_PORT` | `WS2812B_GPIO_Port` |
| `WS2812_GPIO_PIN` | `WS2812B_Pin` |
| `WS2812_GPIO_AF` | `GPIO_AF1_TIM3` |

### Initialization ownership

| Macro | Safe default | Low-overhead default |
|---|---:|---:|
| `WS2812_INIT_GPIO` | 1 | 0 in Balanced/Fastest/Smallest |
| `WS2812_INIT_DMA_CONFIG` | 1 | 0 |
| `WS2812_INIT_DMA_CLOCK` | 1 | 0 |
| `WS2812_INIT_DMA_IRQ` | 1 | 0 |

When set to 0, CubeMX/MSP must provide that setup.

### Driver behavior

| Macro | Default | Description |
|---|---:|---|
| `WS2812_VALIDATE_TIMING` | 1 | Validate timer configuration at Init |
| `WS2812_REQUIRE_EXCLUSIVE_TIM3` | 1 | Reject other timer channels/update-DMA users |
| `WS2812_SAFE_RESTART` | 1 | Reset timer/DMA state before each frame |
| `WS2812_USE_DIRECT_TIM_START` | 0 | Direct CCER/CR1 start and stop |
| `WS2812_ENABLE_BUSY_GUARD` | 1 | Reject re-entrant Send |
| `WS2812_ENABLE_DMA_ERROR_HANDLER` | 1 | Report DMA transfer errors |
| `WS2812_CHECK_DMA_CALLBACK` | 1 | Check callback handle identity |
| `WS2812_WAIT_EVENT` | 1 | Use WFE while waiting for DMA |
| `WS2812_WAIT_WFI` | alias | Legacy alias for `WS2812_WAIT_EVENT` |
| `WS2812_SEND_TIMEOUT_MARGIN_MS` | 0 | Optional wait timeout |
| `WS2812_ENABLE_DIRTY_SKIP` | 1 | Skip re-encoding unchanged frames |
| `WS2812_ENABLE_SETTER_COMPARE` | 1 | Equal setter values leave the frame clean |
| `WS2812_ENABLE_DSB` | 1 | DSB before starting DMA |
| `WS2812_START_FAILURE_CLEANUP` | 1 | Abort DMA after PWM-start failure |
| `WS2812_ASSUME_INITIALIZED` | 0 | Remove the pre-Init Send guard |

### Encoder and optional helpers

| Macro | Default | Description |
|---|---:|---|
| `WS2812_ENCODER_NIBBLE_LUT` | 0 | Packed nibble LUT |
| `WS2812_ENCODER_UNROLL` | 0 | Unroll three colour iterations |
| `WS2812_ENCODER_FRAME` | 2 safe / 0 profiles | Encoder loop layout |
| `WS2812_INIT_CLEAR_UNROLL` | 2 safe / 1 profiles | Init reset-clear layout |
| `WS2812_ENABLE_HUETORGB` | 1 | Compile `HueToRGB()` and demo |
| `WS2812_Example1_SPEED` | 10 | Demo delay is `50 / speed` ms |
| `WS2812_ENABLE_LEGACY_INIT` | 1 | Compile `WS2812_InitDefault()` |
| `WS2812_ENABLE_RUNTIME_HANDLES` | 0 | Compile runtime handle API |
| `WS2812_ENABLE_SPI_FALLBACK` | 0 | Compile the no-DMA SPI transport |
| `WS2812_SPI_TIMEOUT_MS` | 20 | SPI polling timeout |

The full option list, limits and interactions are in [docs/CONFIGURATION.md](docs/CONFIGURATION.md).

## Runtime timer and DMA handles

If the timer and DMA objects are already available and should not be selected by macros:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

The application must configure the timer, GPIO alternate function, DMA update request, DMA clock and IRQ before calling this function. `InitWithHandles()` does not call `HAL_DMA_Init`, `HAL_GPIO_Init` or enable NVIC.

After selecting handles, count changes keep them:

```c
WS2812_Init(4);
```

In a runtime-handle build, `WS2812_Init(count)` before `InitWithHandles()` reports an error.

## No-DMA SPI fallback

The standard driver uses timer PWM and DMA. A separate blocking SPI transport is available when DMA is unavailable. It uses the same cached LED data and does not change the DMA path.

A per-bit timer interrupt is not used because an 800 kHz slot gives only 10 CPU cycles per bit on an 8 MHz Cortex-M0+. The SPI peripheral generates the three bits per slot in hardware while the CPU performs one blocking transfer.

```text
WS2812_ENABLE_SPI_FALLBACK=1
```

```c
WS2812_InitSPI(1);
WS2812_SetLED(0, 0, 64, 255);
WS2812_SendSPI(&hspi1);
```

### SPI setup

| Setting | Value |
|---|---|
| Role | Master |
| Data size | 8-bit |
| Bit order | MSB first |
| Clock polarity / phase | Mode 0 |
| Clock | 2.4 MHz |
| NSS | Not used by the LEDs; keep the SPI CS asserted |
| DMA | Disabled |

Each WS2812B bit is encoded as three SPI bits:

```text
WS2812B 0 -> SPI 100
WS2812B 1 -> SPI 110
```

At 2.4 MHz, three SPI bits take 1.25 µs, matching one WS2812B slot. Connect SPI **MOSI** to the LED data input. SCK is not connected to the LED.

`WS2812_InitSPI()` initializes the cached frame and active count only. It does not configure the timer, DMA, GPIO or SPI peripheral. `WS2812_SendSPI()` returns the HAL status from the blocking `HAL_SPI_Transmit()` call.

The SPI path needs `stm32xx_hal_spi.c` in the project. It does not use timer or DMA interrupts, but it blocks for the full frame. The SPI clock must produce valid WS2812B bit times; verify this on the target.

Both transports share the cached RGB and brightness state, but they do not share hardware setup. After `InitSPI()`, use the SPI calls. To return to DMA output, call `WS2812_Init(count)` after the timer/DMA setup exists.

See [Hardware Setup](docs/HARDWARE.md#spi-no-dma-transport) for wiring and timing details.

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
void WS2812_InitDefault(void);
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
void WS2812_Example1(void);

#if WS2812_ENABLE_RUNTIME_HANDLES
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
#endif

#if WS2812_ENABLE_SPI_FALLBACK
void WS2812_InitSPI(uint16_t led_count);
HAL_StatusTypeDef WS2812_SendSPI(SPI_HandleTypeDef *spi);
#endif
```

`Send()` and `SendSPI()` are blocking and must run in one application context. The DMA IRQ must be enabled while it waits.

See [docs/API.md](docs/API.md) for parameters, state behavior and failure paths.

## Examples

| Example | Description |
|---|---|
| [One LED](examples/01_one_led/one_led.c) | RGB colour cycle |
| [Multi LED](examples/02_multi_led/multi_led.c) | Runtime growth from 1 to 4 LEDs |
| [Brightness fade](examples/03_brightness_fade/brightness_fade.c) | Per-LED brightness |
| [Rainbow](examples/04_rainbow/rainbow.c) | Hue palette animation |
| [Runtime handles](examples/05_runtime_handles/runtime_handles.c) | Application timer and DMA |
| [SPI no-DMA](examples/06_spi_no_dma/spi_no_dma.c) | Blocking SPI transport without timer DMA |

Each example provides `start()` and `poll()` functions. Build settings are in [examples/README.md](examples/README.md).

## Performance

GCC 14.3.1, Cortex-M0+, `-Os`. Instructions are for the two-LED animated benchmark and include Init amortized over 100 frames.

| Configuration | Driver text | Driver RAM | Instructions |
|---|---:|---:|---:|
| Safe default, MAX=16 | 1,394 B | 1,017 B | 353.99 |
| Compact, MAX=8 | 1,078 B | 591 B | 322.05 |
| Balanced, MAX=8 | 672 B | 590 B | 263.10 |
| Balanced direct, MAX=4 | 704 B | 378 B | 282.06 |
| Fastest direct, MAX=8 | 804 B | 590 B | 260.10 |

These are compiler and emulator results, not hardware timing measurements. See [docs/PERFORMANCE.md](docs/PERFORMANCE.md) for RAM and stack details.

## Limitations

- One LED chain per driver instance.
- Three bytes per LED; RGBW is not supported.
- 800 kHz output only.
- The selected timer is dedicated to the driver.
- `Send()` blocks and must not be called from an ISR.
- The selected DMA interrupt must use the correct handle.
- Low-overhead profiles require CubeMX/MSP configuration.
- The SPI fallback needs a suitably clocked SPI peripheral and a MOSI connection to the LED data input.
- No hardware or oscilloscope validation has been performed in this repository.

## Documentation

- [Getting Started](docs/GETTING_STARTED.md)
- [API](docs/API.md)
- [Configuration](docs/CONFIGURATION.md)
- [Hardware Setup](docs/HARDWARE.md)
- [Examples](docs/EXAMPLES.md)
- [Performance](docs/PERFORMANCE.md)
- [Migration](docs/MIGRATION.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)

## License

MIT. See [LICENSE](LICENSE).
