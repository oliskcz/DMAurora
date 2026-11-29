# Getting started

This guide takes an empty STM32CubeMX project to a working LED frame. It uses the real STM32C0 and STM32G0 timer layouts from this repository.

**Contents**

- [Before you start](#before-you-start)
- [1. Add the driver](#1-add-the-driver)
- [2. Configure TIM3](#2-configure-tim3)
- [3. Configure DMA](#3-configure-dma)
- [4. Configure the GPIO and IRQ](#4-configure-the-gpio-and-irq)
- [5. Choose compile definitions](#5-choose-compile-definitions)
- [Using your own timer/DMA handles](#using-your-own-timerdma-handles)
- [6. Write the first program](#6-write-the-first-program)
- [7. Verify the first frame](#7-verify-the-first-frame)
- [8. Move to a low-overhead profile](#8-move-to-a-low-overhead-profile)
- [Runtime count changes](#runtime-count-changes)
- [Checklist](#checklist)

---

## Before you start

You need:

- STM32C031 or STM32G071 project with STM32 HAL
- One timer channel wired to the LED data pin through the correct alternate function
- A TIM3 update DMA channel
- A WS2812B-compatible strip sharing ground with the MCU
- The actual timer clock, PSC and ARR from the project

The driver does not bit-bang. It requires the timer to be configured as a 800 kHz PWM source and the DMA to write the compare register on each timer update.

> **Important**
> The driver treats TIM3 as dedicated to LEDs. Do not use another TIM3 channel, counter, ARR/PSC or update-DMA owner in the same application.

---

## 1. Add the driver

Copy these files into the project:

```text
ws2812.c
ws2812.h
```

Recommended placement:

```text
Drivers/WS2812B/ws2812.c
Drivers/WS2812B/ws2812.h
```

In STM32CubeIDE:

1. Add `Drivers/WS2812B` under **C/C++ Build > Settings > Tool Settings > MCU GCC Compiler > Include paths**.
2. Ensure `ws2812.c` is compiled. If the folder is excluded, mark it as a source folder or add the file explicitly.
3. Keep `main.h` visible to `ws2812.c`; it includes the selected HAL family header.

Generated projects must provide:

- `WS2812B_GPIO_Port` and `WS2812B_Pin` labels, or override `WS2812_GPIO_PORT` / `WS2812_GPIO_PIN`
- `GPIO_AF1_TIM3`, or override `WS2812_GPIO_AF`
- `htim3`
- A DMA handle such as `hdma_tim3_ch3` (C0 default) or `hdma_tim3_up` (G0)

---

## 2. Configure TIM3

Use CubeMX or equivalent HAL initialization to configure the timer used by the project.

### Required timer properties

| Property | Required value |
|---|---|
| Instance | `TIM3` |
| Mode | PWM Generation, channel 1–4 |
| Counting | Edge-aligned, up |
| Clock source | Internal clock |
| Prescaler | Project-specific |
| ARR | Project-specific |
| PWM mode | PWM mode 1 |
| Output polarity | Active high |
| Compare preload | **Enabled** |
| Fast mode | Disabled |
| OCxREF clear input | Disabled |
| Slave mode | Disabled |
| External clock | Disabled |
| One-pulse mode | Disabled |
| Update disable | Disabled |

ARR preload is optional. Compare preload is not optional because the driver relies on the compare pipeline while DMA writes CCR.

### Verified timer values

| Target clock | PSC | ARR | Timer slot rate | Compare 0 | Compare 1 |
|---:|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 800 kHz | 3 | 6 |
| 48 MHz | 0 | 59 | 800 kHz | 18 | 36 |
| 64 MHz | 0 | 79 | 800 kHz | 24 | 48 |

The safe configuration checks the actual `SystemCoreClock`, APB1 divider, PSC and ARR and rejects a mismatch. Other PSC/ARR values are allowed if they produce 800 kHz and the compares are within the valid duty bands.

### C0 project

```text
TIM3
PSC = 0
ARR = 9
Channel 3, PWM mode 1, preload enabled
CCR3 initial value = 0
```

### G0 project

```text
TIM3
PSC = 0
ARR = 79
Channel 4, PWM mode 1, preload enabled
CCR4 initial value = 0
```

---

## 3. Configure DMA

The DMA request is **TIM3 update** (`TIM3_UP`), not a compare-channel request.

| DMA setting | Value |
|---|---|
| Direction | Memory to peripheral |
| Request | `DMA_REQUEST_TIM3_UP` |
| Peripheral increment | Disabled |
| Memory increment | Enabled |
| Peripheral data size | Halfword |
| Memory data size | Halfword for `WS2812_USE_BYTE_DMA=0` |
| Memory data size | Byte for `WS2812_USE_BYTE_DMA=1` |
| Mode | Normal, not circular |
| Priority | High recommended |
| IRQ | Enabled |

### Mapping table

| Project | Handle | DMA instance | IRQ |
|---|---|---|---|
| C0 default | `hdma_tim3_ch3` | `DMA1_Channel1` | `DMA1_Channel1_IRQn` |
| G0 Channel1 | `hdma_tim3_up` | `DMA1_Channel1` | `DMA1_Channel1_IRQn` |
| G0 Channel7 | `hdma_tim3_up` | `DMA1_Channel7` | `DMA1_Ch4_7_DMAMUX1_OVR_IRQn` |

> **Warning**
> STM32G0 has no `DMA1_Channel7_IRQn`. Channel7 shares `DMA1_Ch4_7_DMAMUX1_OVR_IRQn`.

The driver links the DMA handle to the TIM3 update event at `WS2812_Init(count)`.

### Who configures the DMA channel?

| Configuration | DMA channel initialization |
|---|---|
| Default safe | Driver writes fields and calls `HAL_DMA_Init()` |
| `WS2812_PROFILE_COMPACT` | Reuses generated MSP setup |
| `WS2812_PROFILE_BALANCED` | Reuses generated MSP setup |
| `WS2812_PROFILE_FASTEST` | Reuses generated MSP setup |
| `WS2812_PROFILE_SMALLEST` | Reuses generated MSP setup |
| Any low-overhead profile with `WS2812_INIT_DMA_CONFIG=1` | Driver initializes DMA itself |

If reusing MSP setup, confirm that the generated DMA configuration has the sizes listed above. A wrong memory size produces corrupt PWM slots.

---

## 4. Configure the GPIO and IRQ

### GPIO

Select the timer channel alternate function on the LED data pin. For the C0 project, the generated pin labels are used by default:

```c
WS2812_GPIO_PORT   /* defaults to WS2812B_GPIO_Port */
WS2812_GPIO_PIN    /* defaults to WS2812B_Pin */
WS2812_GPIO_AF     /* defaults to GPIO_AF1_TIM3 */
```

The default safe build configures the pin itself. Low-overhead profiles assume CubeMX `HAL_TIM_MspPostInit()` already did so.

### IRQ handler

The vector must call `HAL_DMA_IRQHandler()` with the handle the driver uses.

C0 / G0 Channel1:

```c
void DMA1_Channel1_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_ch3);   /* use hdma_tim3_up on G0 */
}
```

G0 Channel7:

```c
void DMA1_Ch4_7_DMAMUX1_OVR_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_up);
}
```

A wrong handle means the completion callback never reaches the driver and `Send()` can wait forever.

### Interrupt priority

- Safe default enables the DMA IRQ and sets priority `0/0` unless the project overrides it.
- Low-overhead profiles do not enable the IRQ. Enable it in CubeMX or call `HAL_NVIC_EnableIRQ()` yourself.
- Interrupts must be enabled while `Send()` waits unless `WS2812_WAIT_EVENT=0` and `WS2812_SEND_TIMEOUT_MARGIN_MS=0`.

---

## 5. Choose compile definitions

Definitions are normally added in:

```text
Project Properties > C/C++ Build > Settings > MCU GCC Compiler > Preprocessor
```

or in a CMake target:

```cmake
target_compile_definitions(app PRIVATE
    WS2812_PROFILE_BALANCED
    WS2812_USE_DIRECT_TIM_START=1
    WS2812_MAX_LEDS=4
    WS2812_PWM_HIGH_0=3
    WS2812_PWM_HIGH_1=6
)
```

### Recommended mostly-one-LED build

#### STM32C031, 8 MHz, TIM3 CH3

```text
WS2812_PROFILE_BALANCED
WS2812_USE_DIRECT_TIM_START=1
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

C0 defaults provide `DMA1_Channel1`, `hdma_tim3_ch3` and `DMA1_Channel1_IRQn`.

#### STM32G071, 64 MHz, TIM3 CH4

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

For Channel7 replace the last two DMA definitions with:

```text
WS2812_DMA_INSTANCE=DMA1_Channel7
WS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn
```

### Safe first-bring-up build

Remove `WS2812_PROFILE_BALANCED` and `WS2812_USE_DIRECT_TIM_START=1`. Keep `WS2812_MAX_LEDS=4` and the clock-specific definitions. This keeps validation and recovery enabled while debugging the timer, GPIO and DMA.

---

## Using your own timer/DMA handles

If the project already has the exact timer/DMA objects and you do not want timer/channel/DMA names fixed in compile definitions, enable:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

Then initialize with the application’s objects:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

This works with any compatible timer, not just TIM3/CH3/CH4:

```c
WS2812_InitWithHandles(&htim1, TIM_CHANNEL_1, &hdma_tim1_up, 2);
```

### Requirements

The application must have already configured:

- timer clock, PSC/ARR at 800 kHz
- selected channel in PWM mode 1, active high, compare preload
- GPIO alternate function
- DMA channel for the timer update event
- DMA PSIZE=HALFWORD and matching MSIZE
- DMA normal mode, memory increment, fixed peripheral
- DMA clock and IRQ
- IRQ vector calling `HAL_DMA_IRQHandler()` with that DMA handle

`InitWithHandles()` does not call `HAL_DMA_Init`, configure GPIO, enable clocks or enable NVIC. It installs callbacks, links the update DMA, checks the timer if validation is enabled, and prepares the frame.

### Changing count with runtime handles

After the handles are selected:

```c
WS2812_Init(4);       /* same timer/channel/DMA, four active LEDs */
```

In a runtime-handle build, `WS2812_Init(count)` requires that handles were selected first. Calling it first reports an error rather than using hidden compile-time defaults.

### Compile defaults

`WS2812_TIM_HANDLE`, `WS2812_TIM_CHANNEL`, `WS2812_DMA_HANDLE`, DMA instance and IRQ macros are not used by `InitWithHandles`. They remain available for the normal static `WS2812_Init(count)` path.

Runtime handles add a small amount of RAM and text for pointer/dynamic-channel support. See [Configuration](CONFIGURATION.md#runtime-timer-and-dma-handles).

---

## 6. Write the first program

The CubeMX-generated initialization order normally looks like:

```c
HAL_Init();
SystemClock_Config();
MX_GPIO_Init();
MX_DMA_Init();
MX_TIM3_Init();
```

`MX_TIM3_Init()` also invokes the timer MSP post-init that selects the pin alternate function. Call `WS2812_Init(count)` after all of that:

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
    WS2812_SetLED(0, 16, 32, 255);       /* Red, green, blue */
    WS2812_SetBrightness(0, 96);         /* Optional */

    while (1)
    {
        WS2812_Send();                    /* About 130 us for one LED */
        HAL_Delay(500);
        WS2812_SetBrightness(0, 255);
        WS2812_Send();                    /* Full brightness */
        HAL_Delay(500);
    }
}
```

The RGB value `(16, 32, 255)` is encoded on the wire as GRB. Do not pre-swap the channels.

### What Init does

- Validates count `1..WS2812_MAX_LEDS`
- Checks the timer if validation is enabled
- Configures or reuses the DMA channel according to the profile
- Links DMA to the TIM3 update request
- Installs DMA callbacks
- Clears the active reset tail
- Sets every cached brightness to 255
- Marks the frame dirty
- Leaves cached colours intact

---

## 7. Verify the first frame

Use this order to isolate hardware problems:

1. **Safe formal checks**: use the safe build first and set a breakpoint in `Error_Handler()`.
2. **Probe the data pin**: confirm approximately 800 kHz PWM activity during Send.
3. **One pixel only**: configure one LED and transmit solid red, green and blue frames.
4. **DMA IRQ**: confirm the handler reaches `HAL_DMA_IRQHandler()` and Send returns.
5. **GPIO AF**: verify the timer channel is mapped to the physical LED pin.
6. **Ground and supply**: common ground, suitable 5 V supply and level shifting as needed.
7. **Byte DMA scope check**: if byte mode is enabled, confirm the DMA zero-extends bytes into the halfword CCR.

If `WS2812_Init(count)` enters `Error_Handler()`:

- Check `SystemCoreClock`, APB1 divider, PSC and ARR.
- Check compare values for the actual period.
- Check CH3/CH4, PWM mode 1, high polarity and compare preload.
- Disable slave mode, external clock, one-pulse, update-disable and OCxREF-clear.
- Check that no other TIM3 channel or update-DMA user is active.

More symptoms: [Troubleshooting](TROUBLESHOOTING.md).

---

## 8. Move to a low-overhead profile

Once the hardware is proven, the recommended one-LED configuration is:

```text
WS2812_PROFILE_BALANCED
WS2812_USE_DIRECT_TIM_START=1
WS2812_MAX_LEDS=4
```

Measured result for counts 1..4:

| Metric | Value |
|---|---:|
| Driver text | 704 B |
| Driver BSS | 378 B |
| One-LED frame | 130 µs |
| One-LED driver-only animated | 180.96 instructions/frame |
| One-LED driver+HAL animated | 225.63 instructions/frame |

This profile:

- reuses MSP GPIO and DMA configuration
- does not validate timing or exclusive ownership
- does not include Hue/demo or legacy Init
- keeps the pre-Init guard, dirty-frame skip, DSB and WFE
- still supports runtime counts 1..4

If you need validation or the demo functions, stay on the safe default or Compact.

---

## Runtime count changes

`MAX_LEDS` is capacity; the active count is a runtime value.

```c
WS2812_Init(1);                         /* One LED */
WS2812_SetLED(0, 255, 0, 0);
WS2812_Send();

WS2812_Init(4);                         /* Grow to four */
WS2812_SetLED(0, 0, 255, 0);
WS2812_SetLED(1, 0, 0, 255);
WS2812_SetLED(2, 255, 255, 0);
WS2812_SetLED(3, 255, 0, 255);
WS2812_Send();

WS2812_Init(2);                         /* Shrink again */
WS2812_Send();                          /* Existing colours, brightness 255 */
```

Notes:

- Repeated Init is supported, but not during a Send.
- Cached RGB values persist.
- Every brightness resets to 255.
- The new active reset window is cleared so old colours cannot be sent as reset slots.
- Setters above the active count are ignored until the count grows.
- Use `WS2812_FIXED_LED_COUNT=n` only when the count never changes.

---

## Checklist

- [ ] `ws2812.c` compiled and include path set
- [ ] TIM3 CH3 on C0 or CH4 on G0, PWM mode 1, preload enabled
- [ ] PSC/ARR and compares match the actual 800 kHz clock
- [ ] DMA request is TIM3_UP, MSIZE/PSIZE correct, normal mode
- [ ] IRQ vector calls `HAL_DMA_IRQHandler()` with the correct handle
- [ ] GPIO alternate function selected
- [ ] Common ground and adequate LED power
- [ ] `WS2812_Init(count)` called after all MSP initialization
- [ ] `Send()` called from one interruptible thread context
- [ ] Count is capacity-safe and never 0 outside `Error_Handler()`
- [ ] Safe profile used during first bring-up

Next: [API Reference](API.md) · [Examples](EXAMPLES.md) · [Troubleshooting](TROUBLESHOOTING.md)
