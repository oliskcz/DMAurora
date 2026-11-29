# Configuration guide

The driver is configured with compile-time macros. Most projects only need a profile, a capacity, the timer compares and the C0/G0 DMA mapping.

**Contents**

- [How compile definitions work](#how-compile-definitions-work)
- [Capacity versus active count](#capacity-versus-active-count)
- [Recommended configurations](#recommended-configurations)
- [Runtime timer and DMA handles](#runtime-timer-and-dma-handles)
- [Profiles](#profiles)
- [Profile comparison](#profile-comparison)
- [Core settings](#core-settings)
- [Timer and DMA mapping](#timer-and-dma-mapping)
- [Initialization ownership](#initialization-ownership)
- [Safety and failure handling](#safety-and-failure-handling)
- [Encoding and reset options](#encoding-and-reset-options)
- [Legacy API](#legacy-api)
- [Advanced measured options](#advanced-measured-options)
- [Option compatibility notes](#option-compatibility-notes)

---

## How compile definitions work

The header applies profile defaults only when a macro is not already defined. Define project-wide macros from the compiler command line or project preprocessor settings:

```text
Project Properties
  > C/C++ Build
  > Settings
  > MCU GCC Compiler
  > Preprocessor
```

or CMake:

```cmake
target_compile_definitions(app PRIVATE
    WS2812_PROFILE_BALANCED
    WS2812_MAX_LEDS=4
    WS2812_USE_DIRECT_TIM_START=1
    WS2812_PWM_HIGH_0=3
    WS2812_PWM_HIGH_1=6
)
```

Rules:

1. Define options **before** `ws2812.h` is included. Project compiler flags do this automatically.
2. Use the same driver macros for all translation units in the project.
3. Do not define mutually inconsistent values in different files.
4. Command-line definitions override profile defaults.
5. Define only one `WS2812_PROFILE_*` macro.
6. Rebuild the entire project after changing capacity or encoding options.

> **Tip**
> Start from a profile and override only what your board needs. A long list of individual safety macros is not required.

---

## Capacity versus active count

| Concept | Selected by | Changes at runtime? |
|---|---|---|
| **Capacity** | `WS2812_MAX_LEDS` | No |
| **Active count** | `WS2812_Init(count)` | Yes |
| **Fixed specialization** | `WS2812_FIXED_LED_COUNT=n` | No |

Example:

```c
WS2812_Init(1);   /* Only LED 0 is transmitted */
WS2812_Init(4);   /* LEDs 0..3 are transmitted */
```

`WS2812_MAX_LEDS` allocates the static buffers. A larger capacity does not send more LEDs; it only permits a larger runtime count and uses more RAM.

### Approximate driver RAM

Halfword DMA:

| Capacity | PWM slots | Approx. driver BSS | Notes |
|---:|---:|---:|---|
| 1 | 104 | ~219 B | One LED, 80-slot reset |
| 2 | 128 | ~272 B | |
| 4 | 176 | ~378 B | Recommended mostly-one-LED capacity |
| 8 | 272 | ~590 B | Balanced/Fastest/Smallest default |
| 16 | 464 | ~1,017 B | Safe default |

Byte DMA reduces the PWM buffer:

| Capacity | Approx. driver BSS with byte DMA |
|---:|---:|
| 2 | ~168 B |
| 4 | ~274 B |
| 8 | ~318 B |
| 16 | ~550 B |

These figures include cached RGB, brightness, count and state. Linker alignment can add a few bytes. Byte DMA saves RAM but increases encoding instructions.

### When to use a fixed count

Use `WS2812_FIXED_LED_COUNT=n` only when the chain length cannot change:

```text
WS2812_FIXED_LED_COUNT=2
```

The public API remains, but:

- `WS2812_MAX_LEDS` defaults to the fixed count.
- `WS2812_Init(2)` succeeds.
- `WS2812_Init(1)`, `WS2812_Init(3)` and all other counts are rejected.
- `WS2812_InitDefault()` uses the fixed count.
- Runtime shrink/grow is unavailable.

Do **not** use a fixed count for a board that normally has one LED but may grow at runtime.

---

## Recommended configurations

### A. Mostly one LED, occasional 2–4 LED chain

```text
WS2812_PROFILE_BALANCED
WS2812_USE_DIRECT_TIM_START=1
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=<target value>
WS2812_PWM_HIGH_1=<target value>
```

Plus target DMA/channel definitions for G0. This is the recommended balance for this use case: 704 B text, 378 B driver RAM, runtime 1..4, direct start.

### B. First hardware bring-up

Start with the safe defaults and a small capacity:

```text
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=<target value>
WS2812_PWM_HIGH_1=<target value>
```

Keep validation, exclusive checking, safe restart, guards, GPIO and DMA initialization enabled until the hardware works.

### C. Smallest code

```text
WS2812_PROFILE_SMALLEST
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=<target value>
WS2812_PWM_HIGH_1=<target value>
```

Supports runtime counts 1..4, but has no timing/exclusive validation, Hue/demo or legacy Init. MSP must provide GPIO/DMA setup.

### D. Highest CPU throughput, runtime count

```text
WS2812_PROFILE_FASTEST
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=<target value>
WS2812_PWM_HIGH_1=<target value>
```

Uses the packed nibble encoder and direct start; costs more flash than Balanced.

### Target definitions

STM32C031, 8 MHz, TIM3 CH3:

```text
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

STM32G071, 64 MHz, TIM3 CH4:

```text
WS2812_PWM_HIGH_0=24
WS2812_PWM_HIGH_1=48
WS2812_TIM_CHANNEL=TIM_CHANNEL_4
WS2812_DMA_HANDLE=hdma_tim3_up
WS2812_DMA_INSTANCE=DMA1_Channel1
WS2812_DMA_IRQ=DMA1_Channel1_IRQn
```

G0 Channel7 replacement:

```text
WS2812_DMA_INSTANCE=DMA1_Channel7
WS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn
```

No G0 `DMA1_Channel7_IRQn` exists.

---

## Runtime timer and DMA handles

Set:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

to compile:

```c
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer,
                            uint32_t channel,
                            DMA_HandleTypeDef *dma,
                            uint16_t led_count);
```

Then pass the exact objects the application created:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

No `WS2812_TIM_HANDLE`, `WS2812_TIM_CHANNEL`, `WS2812_DMA_HANDLE`, timer instance or DMA instance needs to match a compile-time default for this call. Compile-time DMA mapping macros remain defined for the default `WS2812_Init(count)` path but are not used by runtime-handle initialization.

### Required application setup

Before calling InitWithHandles:

- [ ] Timer clock and GPIO AF configured
- [ ] PSC/ARR yield 800 kHz
- [ ] Selected channel uses PWM mode 1, active high, compare preload
- [ ] DMA request is that timer’s update request
- [ ] DMA PSIZE=HALFWORD, MSIZE byte/halfword as selected
- [ ] DMA normal mode, memory increment, fixed peripheral
- [ ] DMA clock and IRQ enabled
- [ ] IRQ calls `HAL_DMA_IRQHandler()` with the passed DMA handle

`InitWithHandles` does not initialize GPIO, DMA registers, clocks or NVIC. It validates the supplied timer when enabled, installs callbacks, links the update DMA and initializes frame state.

### Lifecycle in handle mode

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
WS2812_Send();

WS2812_Init(4);                 /* keeps htim4 / CH2 / hdma_tim4_up */
WS2812_Send();

WS2812_InitWithHandles(&htim1, TIM_CHANNEL_1, &hdma_tim1_up, 2); /* idle only */
```

In this build, `WS2812_Init(count)` requires handles to have been selected first. It does not fall back to hidden compile-time handles.

### Cost

Runtime handles add RAM for three pointers, dynamic channel/CCR mapping, and a generic timer validator. In the measured Balanced MAX=4 configuration, driver text grows from 704 B to 860 B and driver BSS from 378 B to 390 B. Use the compile-time path when the timer is fixed by the board.

### Compile macros still relevant

| Macro | In runtime-handle mode |
|---|---|
| `WS2812_ENABLE_RUNTIME_HANDLES` | Must be 1 |
| `WS2812_VALIDATE_TIMING` | Validates the supplied timer |
| `WS2812_REQUIRE_EXCLUSIVE_TIM3` | Checks the supplied timer’s channels |
| `WS2812_SAFE_RESTART` | Applies to the supplied handles |
| `WS2812_USE_DIRECT_TIM_START` | Direct start works, including advanced-timer MOE |
| `WS2812_INIT_GPIO` | Not used by `InitWithHandles` |
| `WS2812_INIT_DMA_CONFIG/CLOCK/IRQ` | Not used by `InitWithHandles` |
| `WS2812_DMA_INSTANCE`, DMA IRQ macros | Not used to initialize runtime handles |

The macro name `WS2812_REQUIRE_EXCLUSIVE_TIM3` is retained for compatibility; in runtime mode it applies to the selected timer, not literally TIM3.

---

## Profiles

### Safe default

Enabled by defining no profile.

| Setting | Value |
|---|---|
| Capacity | 16 |
| Start/stop | HAL |
| Timing validation | On |
| Exclusive TIM3 checks | On |
| Safe restart | On |
| GPIO init | On |
| DMA config/clock/IRQ | On |
| Busy guard | On |
| DMA error handler | On |
| Setter compare | On |
| Callback identity check | On |
| Start-failure cleanup | On |
| Hue/demo, legacy Init | On |
| Dirty-frame skip, WFE, DSB | On |
| Encoder | Pair LUT, frame-helper layout |

Use for first bring-up, maximum compatibility and maximum recovery.

### `WS2812_PROFILE_COMPACT`

| Setting | Value |
|---|---|
| Capacity | 8 |
| Start/stop | Direct CCER/CR1 |
| Timing validation | On |
| Exclusive checks | On |
| Safe restart | Off |
| GPIO init | On |
| DMA config/clock/IRQ | Off; MSP must configure |
| Busy/error/setter/callback guards | Off |
| Hue/demo, legacy Init | On |
| Dirty skip, WFE, DSB | On |
| Encoder | Pair LUT, outer loop |

A useful middle ground when timing validation is still wanted but HAL start/stop and several guards are not.

### `WS2812_PROFILE_BALANCED`

| Setting | Value |
|---|---|
| Capacity | 8 |
| Start/stop | HAL |
| Timing/exclusive validation | Off |
| Safe restart | Off |
| GPIO init | Off; MSP owns pin |
| DMA config/clock/IRQ | Off; MSP owns channel |
| Busy/error/setter/callback guards | Off |
| Hue/demo, legacy Init | Off |
| Dirty skip, WFE, DSB | On |
| Encoder | Pair LUT with color unrolling |

Best measured object size and animated CPU while retaining runtime counts. This is the recommended production profile when MSP setup is already proven.

### `WS2812_PROFILE_FASTEST`

Balanced low-overhead behavior plus:

- Direct CCER/CR1 start/stop
- Packed 16-entry nibble LUT
- No timing/exclusive validation
- No Hue/demo or legacy Init
- No redundant GPIO/DMA initialization

Larger text than Balanced, lower encoder instruction count. Use when CPU is more important than the last block of flash.

### `WS2812_PROFILE_SMALLEST`

Balanced-style low-overhead defaults plus:

- Direct start/stop
- Pair LUT without color unrolling
- Minimum named-profile text

Animated CPU is higher than Balanced, but flash is lower. Use when space is the dominant constraint.

---

## Profile comparison

| Feature | Safe | Compact | Balanced | Fastest | Smallest |
|---|---|---|---|---|---|
| Default capacity | 16 | 8 | 8 | 8 | 8 |
| Start/stop | HAL | Direct | HAL | Direct | Direct |
| Timing validation | Yes | Yes | No | No | No |
| Exclusive check | Yes | Yes | No | No | No |
| Safe restart | Yes | No | No | No | No |
| GPIO init | Yes | Yes | No | No | No |
| DMA config | Yes | No | No | No | No |
| DMA clock/IRQ | Yes | No | No | No | No |
| Busy guard | Yes | No | No | No | No |
| DMA error callback | Yes | No | No | No | No |
| Callback identity | Yes | No | No | No | No |
| Hue/demo | Yes | Yes | No | No | No |
| Legacy InitDefault | Yes | Yes | No | No | No |
| Start-failure cleanup | Yes | No | No | No | No |
| Pre-Init Send guard | Yes | Yes | Yes | Yes | Yes |
| Dirty skip | Yes | Yes | Yes | Yes | Yes |
| WFE | Yes | Yes | Yes | Yes | Yes |
| DSB | Yes | Yes | Yes | Yes | Yes |
| Encoder | Pair/frame | Pair/outer | Pair/unrolled | Nibble/unrolled | Pair/outer |

`WS2812_ENCODER_FRAME=2` can be added to Balanced/frame for a 16 B Send frame, but the call-chain lower bound is still about 60 B.

---

## Core settings

| Macro | Default | Purpose |
|---|---:|---|
| `WS2812_MAX_LEDS` | 16 | Static capacity |
| `WS2812_ENABLE_RUNTIME_HANDLES` | 0 | Enable `WS2812_InitWithHandles()` and dynamic timer/DMA selection |
| `WS2812_LED_COUNT` | Deprecated alias | Legacy capacity/count |
| `WS2812_FIXED_LED_COUNT` | 0 | Nonzero compile-time fixed count |
| `WS2812_PWM_HIGH_0` | 18 | Compare value for a 0 bit |
| `WS2812_PWM_HIGH_1` | 36 | Compare value for a 1 bit |
| `WS2812_RESET_SLOTS` | 80 | Trailing low slots |
| `WS2812_LEADING_SLOTS` | 0 | Leading low slots |
| `WS2812_USE_BYTE_DMA` | 0 | Byte memory to halfword peripheral DMA |

### Compare values

The defaults match 48 MHz, PSC=0, ARR=59 and 800 kHz operation.

| Target | `PWM_HIGH_0` | `PWM_HIGH_1` |
|---|---:|---:|
| C0 8 MHz ARR=9 | 3 | 6 |
| Generic 48 MHz ARR=59 | 18 | 36 |
| G0 64 MHz ARR=79 | 24 | 48 |

The safe validator requires a high-bit duty between 20–40% and a zero-bit duty between 50–70% of the period.

### Reset and leading slots

`WS2812_RESET_SLOTS` controls the low tail in the DMA stream. The DMA stream itself is never stopped early for reset.

| Parameter | Default | Minimum | Notes |
|---|---:|---:|---|
| `WS2812_RESET_SLOTS` | 80 | 44 | 80 guarantees 78 low slots |
| `WS2812_LEADING_SLOTS` | 0 | 0 | Must be even in halfword mode |

Use 80 for WS2812B. Some SK6812/WS2812B-V5 strips need a longer reset; increase it if the last pixel flickers or frames merge.

In halfword DMA, the first DMA slot starts at a halfword boundary determined by `LEADING_SLOTS`; leading slots must be even. Byte DMA has no even restriction but still requires an even number of data slots for natural alignment.

### Byte DMA

```text
WS2812_USE_BYTE_DMA=1
```

- DMA MSIZE = BYTE
- DMA PSIZE = HALFWORD
- Length = number of PWM slots/bytes
- Saves PWM buffer RAM
- Costs more encoder instructions
- Requires confirming that the DMA zero-extends bytes into the 16-bit CCR
- Not scope-verified in this workspace

Do not use a DMA mode that packs two bytes into a halfword.

### Dirty-frame and setter options

| Macro | Default | Effect |
|---|---:|---|
| `WS2812_ENABLE_DIRTY_SKIP` | 1 | Unchanged Send still transmits but skips encoding |
| `WS2812_ENABLE_SETTER_COMPARE` | 1 | Equal setter value leaves frame clean |

Setting dirty-skip to 0 makes every Send re-encode. Setting setter-compare to 0 makes every setter mark dirty. These change CPU, not wire output.

---

## Timer and DMA mapping

| Macro | Safe default | Purpose |
|---|---|---|
| `WS2812_TIM_HANDLE` | `htim3` | TIM handle |
| `WS2812_TIM_CHANNEL` | `TIM_CHANNEL_3` | PWM channel |
| `WS2812_DMA_HANDLE` | `hdma_tim3_ch3` | DMA handle linked to TIM3 update |
| `WS2812_DMA_INSTANCE` | `DMA1_Channel1` | DMA peripheral instance |
| `WS2812_DMA_IRQ` | `DMA1_Channel1_IRQn` | DMA interrupt number |
| `WS2812_DMA_REQUEST` | `DMA_REQUEST_TIM3_UP` | DMA request |
| `WS2812_DMA_PRIORITY` | `DMA_PRIORITY_HIGH` | DMA channel priority |
| `WS2812_GPIO_PORT` | `WS2812B_GPIO_Port` | LED pin port |
| `WS2812_GPIO_PIN` | `WS2812B_Pin` | LED pin |
| `WS2812_GPIO_AF` | `GPIO_AF1_TIM3` | Timer alternate function |

The DMA handle is always linked to `TIM_DMA_ID_UPDATE`. The driver does not use compare-channel DMA.

> **G0 warning**
> Set `WS2812_DMA_HANDLE=hdma_tim3_up`. Use `DMA1_Ch4_7_DMAMUX1_OVR_IRQn` for Channel7. `DMA1_Channel7_IRQn` does not exist.

### Channel selection

Valid channels:

- `TIM_CHANNEL_1`
- `TIM_CHANNEL_2`
- `TIM_CHANNEL_3`
- `TIM_CHANNEL_4`

The selected timer channel must be configured as PWM mode 1 with compare preload and active-high polarity.

---

## Initialization ownership

| Macro | Safe default | Low overhead | Effect |
|---|---:|---:|---|
| `WS2812_INIT_GPIO` | 1 | 0 in Balanced/Fastest/Smallest | Configure pin alternate function |
| `WS2812_INIT_DMA_CONFIG` | 1 | 0 in named low-overhead profiles | Program DMA fields and call `HAL_DMA_Init()` |
| `WS2812_INIT_DMA_CLOCK` | 1 | 0 | Enable DMA clock |
| `WS2812_INIT_DMA_IRQ` | 1 | 0 | Set priority and enable DMA IRQ |
| `WS2812_DMA_IRQ_PRIORITY` | 0 | 0 | IRQ preemption priority |
| `WS2812_DMA_IRQ_SUBPRIORITY` | 0 | 0 | IRQ subpriority |

### Reusing MSP configuration

When `WS2812_INIT_DMA_CONFIG=0`:

- DMA channel must already be initialized by CubeMX/MSP.
- TIM3 update request must be selected.
- Peripheral size must be halfword.
- Memory size must match byte/halfword mode.
- Normal mode, memory increment, peripheral increment disabled.
- DMA clock and IRQ must be enabled.
- Callbacks and the TIM3 update link are still set by `WS2812_Init(count)`.

If any of those differ, keep `WS2812_INIT_DMA_CONFIG=1` or fix CubeMX.

### GPIO reuse

`WS2812_INIT_GPIO=0` assumes `HAL_TIM_MspPostInit()` has selected the timer channel alternate function on the LED pin. If the pin remains low or idle, restore `WS2812_INIT_GPIO=1` for diagnosis.

---

## Safety and failure handling

| Macro | Safe default | Effect |
|---|---:|---|
| `WS2812_VALIDATE_TIMING` | 1 | Validate clock/ARR/PSC/channel/mode/duty at Init |
| `WS2812_REQUIRE_EXCLUSIVE_TIM3` | 1 | Reject foreign channel/update-DMA ownership |
| `WS2812_SAFE_RESTART` | 1 | Stop/abort/reset to a known state before each frame |
| `WS2812_USE_DIRECT_TIM_START` | 0 | Direct CCER/CR1 start/stop instead of HAL |
| `WS2812_ENABLE_BUSY_GUARD` | 1 | Reject re-entrant Send |
| `WS2812_ENABLE_DMA_ERROR_HANDLER` | 1 | Convert DMA transfer error to Error_Handler |
| `WS2812_CHECK_DMA_CALLBACK` | 1 | Verify callback handle identity |
| `WS2812_START_FAILURE_CLEANUP` | 1 | Disable DMA/abort after PWM start failure |
| `WS2812_ASSUME_INITIALIZED` | 0 | Remove pre-Init Send guard |

### Timing validation

When enabled, Init rejects:

- Wrong TIM3 instance or NULL timer
- Wrong channel or GPIO mode
- ARR/PSC combination that does not produce 800 kHz
- Wrong slot duration or duty bands
- Missing compare preload
- Fast mode
- Wrong PWM mode
- OCxREF clear enable
- Wrong polarity
- Slave mode or external clock
- OPM/UDIS, center-aligned or down-counting mode
- Update DMA already active
- Own channel already enabled or counter already running

Validation is an Init-time register check, not an analog waveform measurement.

### Exclusive TIM3

TIM3 is treated as a dedicated peripheral. Send checks foreign channel enables before restart writes when enabled. Sharing the counter, ARR/PSC or update DMA is unsupported.

### Safe restart

Safe restart makes repeated/interrupted sends recoverable by stopping the channel, disabling update/CC DMA, aborting DMA, forcing CCR/CNT to zero and issuing an update event. It costs flash and CPU. Low-overhead profiles disable it and must not be used with interrupted transfers unless the application handles recovery.

### Direct start

Direct start:

- Updates HAL channel state
- Preserves other CCxE bits
- Clears CEN only when no channel enable remains
- Avoids HAL start/stop call overhead and linked firmware size
- Still assumes exclusive internal-clock PWM mode ownership

HAL start remains the safe default.

### Timeout

```text
WS2812_SEND_TIMEOUT_MARGIN_MS=<ms>
```

Default 0 means no timeout. When nonzero, Send waits at most `ceil(slots/800) + margin` HAL ticks. Requires a running `HAL_GetTick()` and a wake source. A stopped tick prevents timeout.

### WFE

`WS2812_WAIT_EVENT` defaults to 1. Send sleeps with WFE while waiting for DMA completion. `WS2812_WAIT_WFI` is a legacy alias for the same setting; it does **not** select WFI. The emitted code has WFE and no WFI.

---

## Encoding and reset options

| Macro | Default | Meaning |
|---|---:|---|
| `WS2812_ENCODER_NIBBLE_LUT` | 0 (1 Fastest) | 16-entry packed 4-slot LUT |
| `WS2812_ENCODER_UNROLL` | 0 (1 Balanced) | Unroll three colors |
| `WS2812_ENCODER_FRAME` | 2 safe / 0 low | Outer-loop code layout |
| `WS2812_INIT_CLEAR_UNROLL` | 2 safe / 1 low | Init reset stores per iteration |
| `WS2812_ENABLE_DSB` | 1 | DSB before arming DMA |

### Pair or nibble LUT?

| Encoder | Extra text | Animated CPU | Use |
|---|---:|---:|---|
| Pair LUT | Baseline | Higher | Size-oriented |
| Packed nibble LUT | +112 B | Lower (about 22 instructions/frame in HAL two-LED profile) | CPU-oriented |

Both preserve GRB order and brightness scaling. In halfword mode the nibble table is stored as packed 32-bit words.

### Frame layout

- `WS2812_ENCODER_FRAME=0`: outer LED loop in Send, noinline LED encoder.
- `1`: frame helper with an inlined LED body.
- `2`: frame helper calling a noinline LED body.

These are measured code-layout choices, not functional differences. Defaults are selected per profile. Mode 1 was not faster for the pair encoder in this workspace.

### DSB

The default DSB makes CPU stores visible before DMA is armed. Cortex-M0+ has no data cache, but removing the barrier changes ordering assumptions and should only be done after an application-level audit. All named profiles keep it enabled.

### Reset clearing unroll

`WS2812_INIT_CLEAR_UNROLL=2` uses two stores per loop iteration in the safe profile. Low-overhead profiles use 1 for smaller code. Reset clearing happens only in Init, never per Send.

### Fixed count and assumptions

`WS2812_FIXED_LED_COUNT=n` specializes the loop count and DMA length. Runtime counts become unavailable.

`WS2812_ASSUME_INITIALIZED=1` removes the pre-Init Send guard. With a runtime count this is only accepted when `WS2812_ENCODER_FRAME=0`; otherwise compilation fails because the frame encoder uses a do/while count loop. Prefer leaving this off.

---

## Legacy API

### `WS2812_ENABLE_LEGACY_INIT`

Default 1. Enables:

```c
void WS2812_InitDefault(void);
```

which calls `WS2812_Init(WS2812_LED_COUNT)`.

Set to 0 to remove the helper and legacy dependency.

### `WS2812_LED_COUNT`

Deprecated alias for capacity:

```text
WS2812_LED_COUNT=2
```

If `WS2812_MAX_LEDS` is absent, `WS2812_MAX_LEDS` follows `WS2812_LED_COUNT`. In a fixed build, `WS2812_LED_COUNT` defaults to the fixed count. New code should use `WS2812_MAX_LEDS` and `WS2812_Init(count)`.

### `WS2812_ENABLE_HUETORGB`

Default 1 except in Balanced/Fastest/Smallest. Enables `HueToRGB()` and `WS2812_Example1()`. Set to 0 for smaller flash.

### `WS2812_Example1_SPEED`

Default 10. Demo delay is `50 / WS2812_Example1_SPEED` ms. Speed 10 = 5 ms. This is an integer expression and must not be 0.

---

## Advanced measured options

| Option | Safe | Compact | Balanced | Fastest | Smallest |
|---|---:|---:|---:|---:|---:|
| `MAX_LEDS` | 16 | 8 | 8 | 8 | 8 |
| `ENCODER_NIBBLE_LUT` | 0 | 0 | 0 | 1 | 0 |
| `ENCODER_UNROLL` | 0 | 0 | 1 | 0 | 0 |
| `ENCODER_FRAME` | 2 | 0 | 0 | 0 | 0 |
| `INIT_CLEAR_UNROLL` | 2 | 1 | 1 | 1 | 1 |
| `CHECK_DMA_CALLBACK` | 1 | 0 | 0 | 0 | 0 |
| `START_FAILURE_CLEANUP` | 1 | 0 | 0 | 0 | 0 |
| `ASSUME_INITIALIZED` | 0 | 0 | 0 | 0 | 0 |
| `ENABLE_DSB` | 1 | 1 | 1 | 1 | 1 |

FASTEST also sets direct start and nibble LUT. BALANCED sets HAL start and pair unrolling. These defaults can be overridden individually.

---

## Option compatibility notes

- `WS2812_USE_BYTE_DMA=1` requires MSP/driver DMA memory size BYTE.
- Halfword mode requires `LEADING_SLOTS` even.
- `WS2812_FIXED_LED_COUNT` must be 1..255 and not exceed `WS2812_MAX_LEDS`.
- `WS2812_MAX_LEDS` is limited to 255 because setter indices are `uint8_t`.
- `WS2812_RESET_SLOTS` minimum is 44.
- `WS2812_ASSUME_INITIALIZED` + runtime count + frame encoder is rejected.
- `WS2812_LED_COUNT` greater than capacity is rejected at compile time.
- The selected timer must produce a slot duration no longer than 1000 timer ticks.
- Low-overhead profiles require the application to own TIM3 exclusively even though they do not check it at runtime.
- Compile with `-Wall -Wextra -Werror` when changing options to catch macro/undefined-name errors early.

---

Next: [Hardware Setup](HARDWARE.md) · [Performance](PERFORMANCE.md) · [API Reference](API.md)
