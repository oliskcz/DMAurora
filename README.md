# DMAurora

**DMA-driven WS2812B lighting for STM32C0 / STM32G0. Tiny, fast, runtime-sized. No bit-banging. No per-bit interrupts.**

```text
STM32C0 / STM32G0  ·  Cortex-M0+  ·  TIM PWM + DMA  ·  GRB wire order  ·  API version 3
```

| | |
|---|---|
| **Targets** | STM32C031 and STM32G071 projects in this repository |
| **Timer** | TIM3 update event drives compare-register DMA |
| **Frame rate** | Fixed by the 800 kHz LED protocol, not by CPU speed |
| **Typical one-LED frame** | 130 µs with default 80-slot reset |
| **Runtime count** | `WS2812_Init(1..WS2812_MAX_LEDS)` |
| **Colour input** | RGB, 8 bits per channel |
| **RAM model** | Static capacity buffer, no heap |
| **Build** | C99, GCC 14.3.1 and 13.3.1 checked |

> **New here?**
> Read [Getting Started](docs/GETTING_STARTED.md), then use the [API Reference](docs/API.md).
> For the exact C0/G0 configuration, see [Configuration](docs/CONFIGURATION.md) and [Hardware Setup](docs/HARDWARE.md).

---

## Contents

- [Why this library](#why-this-library)
- [How it works](#how-it-works)
- [Supported projects](#supported-projects)
- [Installation](#installation)
- [Quick start](#quick-start)
- [Library concepts](#library-concepts)
- [API at a glance](#api-at-a-glance)
- [Profiles](#profiles)
- [Examples](#examples)
- [Performance](#performance)
- [Rules and limitations](#rules-and-limitations)
- [Documentation map](#documentation-map)
- [Verification status](#verification-status)

---

## Why this library

- **Runtime chain length.** The active LED count is passed to `WS2812_Init(count)`. The capacity is chosen separately with `WS2812_MAX_LEDS`.
- **Bring your own timer and DMA.** Enable runtime handles and pass the application’s actual handles: `WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, count)`.
- **No bit-banging.** One timer channel generates the 800 kHz waveform and DMA supplies each compare value.
- **Correct GRB order.** The public API takes red, green, blue; the wire stream is generated as green, red, blue.
- **Per-LED brightness.** 256 brightness levels per LED, without another global brightness layer.
- **Small and configurable.** Safe defaults retain validation and recovery. Presets trade checks for flash, RAM or CPU when the project already owns the hardware setup.
- **Measured profiles.** The Balanced profile is 672 B of driver text and 263.10 driver-only animated instructions/frame for two LEDs, versus 732 B and 269.90 for the DeepSeek reference, while retaining runtime counts.
- **One-LED friendly.** For normal one-LED use with occasional 2–4 LED chains: Balanced + direct start + `MAX_LEDS=4` gives 704 B text, 378 B static RAM and 130 µs one-LED frames.
- **Tested data model.** The final matrix compares 68,408 complete DMA streams against an independent GRB/brightness model on two GCC versions.

This is **not** an Arduino Framework library. It is a plain C driver for STM32 HAL projects and expects CubeMX/MSP timer, DMA, GPIO and IRQ ownership.

---

## How it works

Each WS2812B bit is a PWM duty cycle on one timer channel:

```text
0 bit: high for 30% of 1.25 us
1 bit: high for 60% of 1.25 us
Each LED: 24 bits, GRB order, MSB first
Frame: leading-low slots + 24 bits per LED + reset-low slots
```

The timer runs continuously in PWM mode 1 at 800 kHz. Every update event requests one DMA transfer into the compare register. This produces one slot without CPU intervention.

```text
timer update ──> DMA request ──> CCR = next PWM slot
                                   │
                                   └── LED data pin
```

The timer and DMA configuration are checked at Init by the safe configuration. `Send()` only rebuilds the encoded slots when the cached colours or brightness changed, but every `Send()` still starts a complete DMA frame.

[Back to top](#contents)

---

## Supported projects

| MCU | Clock | TIM3 setup | Compare values | DMA |
|---|---:|---|---|---|
| STM32C031 | 8 MHz | CH3, PSC=0, ARR=9 | 3 / 6 | DMA1 Channel1, default `hdma_tim3_ch3` |
| STM32G071 | 64 MHz | CH4, PSC=0, ARR=79 | 24 / 48 | `hdma_tim3_up`, DMA1 Channel1 or Channel7 |
| Generic check | 48 MHz | Any CH1–CH4, PSC=0, ARR=59 | 18 / 36 | Must match generated MSP |

The 8/48/64 MHz rows are the verified configurations. Other clock/PSC/ARR combinations are accepted when validation succeeds and compares remain inside the required duty bands. See [Hardware Setup](docs/HARDWARE.md).

### LED compatibility

Designed for **3 bytes per pixel, 800 kHz, single-wire, GRB** WS2812B-family chains.

| Device class | Support |
|---|---|
| Classic WS2812B | Yes |
| WS2812B-V5 and similar long-reset variants | Use a longer `WS2812_RESET_SLOTS`; confirm the datasheet |
| SK6812 RGB (3-channel, same protocol) | May work with an appropriate reset length; not scope-verified here |
| RGBW / 4 bytes per pixel | No |
| 400 kHz variants | No |
| APA102 / DotStar / SPI LEDs | No |

“Compatible” strips can differ in reset timing, colour order, data thresholds and power requirements. Validate the exact part.

[Back to top](#contents)

---

## Installation

1. Copy `ws2812.c` and `ws2812.h` into the project, for example `Drivers/WS2812B/`.
2. Add that directory to the compiler include path.
3. Add `ws2812.c` to the application source list.
4. Configure TIM3, the GPIO alternate function, DMA and the DMA IRQ in CubeMX/MSP.
5. Add the project-specific `WS2812_*` compile definitions.
6. Call `WS2812_Init(count)` after the generated `MX_*_Init()` calls.

```c
#include "ws2812.h"

WS2812_Init(1);
WS2812_SetLED(0, 0, 64, 255);
WS2812_Send();
```

For CubeMX steps and IRQ handlers, see [Getting Started](docs/GETTING_STARTED.md).

[Back to top](#contents)

---

## Quick start

### Recommended mostly-one-LED configuration

This supports one LED normally and can grow to 2–4 LEDs at runtime:

```text
WS2812_PROFILE_BALANCED
WS2812_USE_DIRECT_TIM_START=1
WS2812_MAX_LEDS=4
```

Add the actual timer values:

| Target | Additional definitions |
|---|---|
| STM32C0 8 MHz CH3 | `WS2812_PWM_HIGH_0=3`, `WS2812_PWM_HIGH_1=6` |
| STM32G0 64 MHz CH4 | `WS2812_PWM_HIGH_0=24`, `WS2812_PWM_HIGH_1=48`, `WS2812_TIM_CHANNEL=TIM_CHANNEL_4`, `WS2812_DMA_HANDLE=hdma_tim3_up`, `WS2812_DMA_INSTANCE=DMA1_Channel1`, `WS2812_DMA_IRQ=DMA1_Channel1_IRQn` |

For a G0 project using DMA1 Channel7, use `DMA1_Channel7` and `DMA1_Ch4_7_DMAMUX1_OVR_IRQn`. There is no `DMA1_Channel7_IRQn` on STM32G0.

The Balanced profile reuses the GPIO and DMA channel configuration already generated by CubeMX. The project must enable the DMA clock and IRQ. It disables timing validation, Hue/demo and legacy Init by default.

### Prefer to pass your own timer/DMA handles?

No timer instance or channel is hard-coded with runtime handles:

```text
WS2812_PROFILE_BALANCED
WS2812_ENABLE_RUNTIME_HANDLES=1
WS2812_MAX_LEDS=4
```

```c
/* htim4/hdma_tim4_up are initialized by the application or CubeMX. */
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

The supplied DMA channel must be configured for the selected timer’s update event, and the timer pin must already have its GPIO alternate function. Runtime handle builds do not call `HAL_DMA_Init()`, enable clocks/IRQs, or touch GPIO. See [Runtime timer handles](docs/CONFIGURATION.md#runtime-timer-and-dma-handles).

### First program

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

    WS2812_Init(1);                       /* One active LED */
    WS2812_SetLED(0, 0, 64, 255);         /* API order: R, G, B */
    WS2812_SetBrightness(0, 128);         /* Optional, per LED */

    while (1)
    {
        WS2812_Send();                    /* Blocking: about 130 us */
        HAL_Delay(500);
    }
}
```

### Use more than one LED later

```c
WS2812_Init(3);                           /* Reconfigure active chain */
WS2812_SetLED(0, 255, 0, 0);
WS2812_SetLED(1, 0, 255, 0);
WS2812_SetLED(2, 0, 0, 255);
WS2812_Send();
```

`Init(3)` preserves cached colours, resets every cached brightness to 255, clears the new reset tail, and forces the next frame to re-encode. See [`WS2812_Init`](docs/API.md#ws2812_init).

### First bring-up or maximum safety

Use the safe default first when debugging a new board:

```text
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3        # C0
WS2812_PWM_HIGH_1=6
```

For G0 add the CH4/DMA definitions above. The safe default validates the timer, uses HAL start/stop, installs busy/error guards and initializes GPIO and DMA itself. Once the hardware is proven, switch to Balanced if its smaller/flash-faster tradeoffs fit the project.

[Back to top](#contents)

---

## Library concepts

### Capacity versus active count

| Setting | Meaning | When chosen |
|---|---|---|
| `WS2812_MAX_LEDS` | Static buffer capacity | Compile time |
| `WS2812_Init(count)` | Active LEDs transmitted | Runtime |
| `WS2812_FIXED_LED_COUNT` | Optional compile-time specialization | Compile time |

For a mostly-one-LED device, choose capacity 4 and call `Init(1)`. Do not choose `FIXED_LED_COUNT=1` unless the chain can never grow; fixed builds reject every other count.

### Colours are cached

`SetLED()` writes a cached RGB value. It does not transmit. `Send()` encodes the cached colours and starts DMA. Calling `Send()` twice transmits the same frame twice. With the default dirty-skip option, the second call does not spend CPU re-encoding it.

### Brightness is per LED

Brightness is applied to each channel with:

```text
scaled = (colour * (brightness + 1)) >> 8
```

- 255 = full output
- 0 = black
- Values in between scale all three channels of that LED
- There is no gamma correction and no second global brightness setting

### One frame, one blocking call

`Send()` waits for the DMA completion IRQ and stops the timer before returning. It is not safe to call from an ISR, from two threads, or while changing the cached colours from another context.

[Back to top](#contents)

---

## API at a glance

| Function | Purpose |
|---|---|
| `WS2812_Init(count)` | Configure the compile-time timer/DMA path and select 1..MAX active LEDs |
| `WS2812_InitWithHandles(timer, channel, dma, count)` | Optional runtime-handle initialization |
| `WS2812_GetLedCount()` | Return the active count, or 0 before Init |
| `WS2812_SetLED(led, r, g, b)` | Cache one RGB colour |
| `WS2812_SetBrightness(led, level)` | Cache one per-LED brightness |
| `WS2812_Send()` | Encode if needed and transmit a complete frame |
| `WS2812_InitDefault()` | Legacy helper using `WS2812_LED_COUNT` |
| `HueToRGB(h, &r, &g, &b)` | Optional 256-step hue helper |
| `WS2812_Example1()` | Optional legacy one/two-LED hue demo |

Full parameters and edge cases: [API Reference](docs/API.md).

[Back to top](#contents)

---

## Profiles

Choose one profile macro, then override any specific setting if needed.

| Profile | Best for | Key tradeoffs |
|---|---|---|
| **Safe default** | Bring-up and maximum checking | MAX=16 by default, timing/exclusive validation, safe restart, guards, HAL start, GPIO/DMA setup, Hue/legacy on |
| **`WS2812_PROFILE_COMPACT`** | Smaller builds that still validate timing | MAX=8, direct start, validation on; safe restart and several guards off; project owns DMA setup |
| **`WS2812_PROFILE_BALANCED`** | Best size and animated-CPU balance | MAX=8, HAL start, pair encoder, MSP GPIO/DMA reuse; validation, Hue/legacy off; pre-Init guard, WFE and DSB retained |
| **`WS2812_PROFILE_FASTEST`** | Lowest encoder work with direct start | MAX=8, nibble LUT, larger text than Balanced |
| **`WS2812_PROFILE_SMALLEST`** | Minimum text/full firmware | MAX=8, direct start, pair LUT without unrolling; slower animation |
| **Balanced + direct + MAX=4** | Mostly one LED, occasional chain | 704 B text, 378 B driver RAM, runtime 1..4 |

> Profiles that disable timing/exclusive validation assume the project has already verified the timer and owns TIM3 exclusively.

Detailed preset values and every option: [Configuration](docs/CONFIGURATION.md).

[Back to top](#contents)

---

## Examples

Five ready-to-integrate application modules live in [`examples/`](examples/README.md). They compile on GCC 13.3.1 and 14.3.1:

| Module | What it shows |
|---|---|
| [`01_one_led`](examples/01_one_led/one_led.c) | One LED, RGB order, scheduled updates |
| [`02_multi_led`](examples/02_multi_led/multi_led.c) | Runtime growth from 1 to 4 LEDs |
| [`03_brightness_fade`](examples/03_brightness_fade/brightness_fade.c) | Per-LED brightness breathing |
| [`04_rainbow`](examples/04_rainbow/rainbow.c) | HueToRGB palette animation |
| [`05_runtime_handles`](examples/05_runtime_handles/runtime_handles.c) | User-supplied timer/channel/DMA |

Copy the desired module, call its `start()` after CubeMX initialization, and poll it from the main loop. See the [example guide](examples/README.md).

Longer walkthroughs with complete snippets:

- [One LED](docs/EXAMPLES.md#one-led)
- [Multiple LEDs with runtime count changes](docs/EXAMPLES.md#multiple-leds)
- [Per-LED brightness](docs/EXAMPLES.md#brightness)
- [Rainbow using HueToRGB](docs/EXAMPLES.md#rainbow)
- [Safe first bring-up](docs/EXAMPLES.md#first-bring-up)
- [Migration from the legacy API](docs/MIGRATION.md)

[Back to top](#contents)

---

## Performance

Measured with GCC 14.3.1, Cortex-M0+, `-Os`, including one-time Init in 100-frame averages:

| Configuration | Driver text | Driver BSS | Driver animated | Driver+HAL animated | One/two-LED frame |
|---|---:|---:|---:|---:|---:|
| DeepSeek reference | 732 B | 269 B | 269.90 | 365.09 | 160 µs |
| **Balanced** | **672 B** | 590 B | **263.10** | **358.77** | 160 µs |
| Balanced + direct, MAX=4 | 704 B | 378 B | 282.06 | 326.73 | 160 µs |
| **Balanced + direct, MAX=4, 1 LED** | 704 B | 378 B | **180.96** | **225.63** | **130 µs** |
| Safe default | 1,394 B | 1,017 B | 353.99 | 476.77 | 160 µs |
| Fastest direct | 804 B | 590 B | 260.10 | 304.77 | 160 µs |

CPU work is far below the fixed protocol time, so these differences do not change the LED wire frame rate. Full profile tables, stack interpretation and measurement methodology: [Performance](docs/PERFORMANCE.md) and [OPTIMIZATION.md](OPTIMIZATION.md).

[Back to top](#contents)

---

## Rules and limitations

1. **Call `WS2812_Init(count)` first.** `Send()` before Init is a no-op by default.
2. **The selected timer is dedicated to this driver.** Sharing its counter, ARR/PSC, channels or update DMA is unsupported. TIM3 is only the compile-time default.
3. **The DMA IRQ must call `HAL_DMA_IRQHandler()` with the same handle.** A wait with no completed IRQ can block forever. Runtime-handle builds do not configure or enable the IRQ for you.
4. **Keep `Send()` single-threaded.** Setters are not atomic against an active frame.
5. **The DMA destination must be the active timer CCR.** Use the documented channel/DMA mapping.
6. **Do not share the DMA channel or override TIM3 registers while a frame is active.**
7. **Reset length depends on the strip.** The default 80 slots guarantees 78 low slots; some newer strips need longer lows.
8. **Byte-to-halfword DMA is not scope-verified here.** Confirm zero-extension on the selected DMA if `WS2812_USE_BYTE_DMA=1`.
9. **No heap and no dynamic buffers.** Capacity is fixed at compile time.
10. **No hardware validation is claimed for this workspace.** All final verification is compiled-code/emulator/golden-model verification.

[Back to top](#contents)

---

## Documentation map

| Document | Contents |
|---|---|
| [Documentation index](docs/README.md) | Task-based entry points and learning paths |
| [Getting Started](docs/GETTING_STARTED.md) | CubeMX setup, first build, first LED, bring-up order |
| [API Reference](docs/API.md) | Every public function, state changes, errors, timing |
| [Configuration](docs/CONFIGURATION.md) | Every macro, profile defaults, target-ready examples |
| [Hardware Setup](docs/HARDWARE.md) | Timer, DMA, IRQ, reset, wiring and timing requirements |
| [Ready examples](examples/README.md) | Compile-checked start/poll application modules |
| [Examples guide](docs/EXAMPLES.md) | Copyable one-LED, multi-LED, fade and rainbow programs |
| [Performance](docs/PERFORMANCE.md) | Size, CPU, RAM, stack and frame-time measurements |
| [Migration](docs/MIGRATION.md) | Old API, legacy names and variant migration |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | Symptom-based debugging and known limitations |
| [Benchmark harness](bench/README.md) | Exact build/test commands and raw measurement method |
| [Optimization report](OPTIMIZATION.md) | Full before/after engineering and verification report |

[Back to top](#contents)

---

## Verification status

- GCC 14.3.1 and GCC 13.3.1 matrix: **46/46 entries each**
- **68,408 complete DMA streams** compared to a golden GRB/brightness model
- **11,264 hue values** checked across both compilers
- C0 8/48 MHz, G0 64 MHz CH4 and both G0 DMA mappings
- Halfword and byte DMA, HAL and direct start, leading 0/2, reset 44/80
- Runtime counts 1..MAX, fixed counts, invalid count/timing rejection, returning `Error_Handler`, C++ translation units

No physical STM32, LED strip, logic analyzer or oscilloscope was used. Electrical timing, GPIO AF correctness on a physical board, and mixed-width DMA behavior remain target-validation items. See [Verification](bench/README.md#golden-model-and-fault-verification).

[Back to top](#contents)
