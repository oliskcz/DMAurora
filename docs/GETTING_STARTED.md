# Getting started

This guide assumes an STM32CubeMX project using the STM32 HAL. STM32C0 and STM32G0 are the configurations tested in this repository; other STM32 families use the same steps with their own timer, DMA and pin definitions. The driver does not initialize the timer for you, and it is not an Arduino library.

## 1. Add the source files

Copy `ws2812.c` and `ws2812.h` into the project, for example:

```text
Drivers/WS2812B/ws2812.c
Drivers/WS2812B/ws2812.h
```

Add `Drivers/WS2812B` to the compiler include path and make sure `ws2812.c` is compiled.

The project must define the LED GPIO labels expected by the default configuration, or override them:

```c
WS2812B_GPIO_Port
WS2812B_Pin
GPIO_AF1_TIM3
```

Low-overhead profiles can skip driver GPIO configuration because CubeMX MSP owns the pin.

## 2. Configure TIM3

Configure the timer as a 800 kHz PWM source.

| Setting | Value |
|---|---|
| Instance | TIM3 by default |
| Mode | PWM Generation, channel 1–4 |
| Counter mode | Edge-aligned, up |
| Clock source | Internal |
| PWM mode | PWM mode 1 |
| Output polarity | Active high |
| Compare preload | Enabled |
| Fast mode | Disabled |
| OCxREF clear | Disabled |
| Slave mode | Disabled |
| External clock | Disabled |
| One-pulse mode | Disabled |
| Update disable | Disabled |

ARR preload is optional.

### Verified timer values

| Clock | PSC | ARR | Compare for 0 | Compare for 1 |
|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 3 | 6 |
| 48 MHz | 0 | 59 | 18 | 36 |
| 64 MHz | 0 | 79 | 24 | 48 |

The C0 project uses TIM3 CH3. The G0 project uses TIM3 CH4.

Other PSC/ARR combinations are valid when they produce an 800 kHz slot rate and the compare values remain inside the required duty bands.

## 3. Configure DMA

The DMA request is the timer **update** event, not a compare-channel request.

| Setting | Value |
|---|---|
| Direction | Memory to peripheral |
| Request | `DMA_REQUEST_TIM3_UP` by default |
| Peripheral increment | Disabled |
| Memory increment | Enabled |
| Peripheral size | Halfword |
| Memory size | Halfword, or byte with `WS2812_USE_BYTE_DMA=1` |
| Mode | Normal |
| Priority | High recommended |
| DMA IRQ | Enabled |

### G0 DMA mapping

`WS2812_DMA_HANDLE` should be `hdma_tim3_up`.

| DMA channel | IRQ |
|---|---|
| `DMA1_Channel1` | `DMA1_Channel1_IRQn` |
| `DMA1_Channel7` | `DMA1_Ch4_7_DMAMUX1_OVR_IRQn` |

STM32G0 does not have `DMA1_Channel7_IRQn`.

Configure the DMA channel in CubeMX for the low-overhead profiles. The default profile can configure it at `WS2812_Init()`.

## 4. Add the interrupt handler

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

The handle passed to `HAL_DMA_IRQHandler()` must be the one selected in `WS2812_DMA_HANDLE`.

## 5. Add build definitions

The driver defaults are 48 MHz, ARR=59 and compares 18/36. Override them for the actual board.

### STM32C031, 8 MHz

```text
WS2812_PROFILE_BALANCED
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=3
WS2812_PWM_HIGH_1=6
```

### STM32G071, 64 MHz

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

The C0 and G0 blocks above are the tested reference configurations. Other STM32 families use their own timer instance, channel, DMA handle, DMA instance, IRQ and GPIO alternate function.

For first hardware bring-up, omit `WS2812_PROFILE_BALANCED`. The safe default uses HAL start/stop, validates the timer and initializes GPIO/DMA itself.

## 6. Initialize and send

Call `WS2812_Init()` after the CubeMX-generated initialization:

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

`WS2812_SetLED()` accepts red, green and blue. The driver handles GRB wire order.

## Runtime timer and DMA selection

To use application-owned handles, enable:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

Then initialize with:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```

The timer, GPIO alternate function, DMA channel, DMA clock and IRQ must already be configured. `InitWithHandles()` installs callbacks and links the update DMA, but does not call `HAL_DMA_Init`, configure GPIO or enable NVIC.

After handles are selected, `WS2812_Init(count)` keeps them:

```c
WS2812_Init(4);
```

In a runtime-handle build, calling `WS2812_Init(count)` before `InitWithHandles()` reports an error.

## What Init does

- Selects the active LED count.
- Validates the timer when validation is enabled.
- Configures or reuses DMA according to the profile.
- Links DMA to the timer update request.
- Installs DMA callbacks.
- Clears the active reset window.
- Resets all cached brightness values to 255.
- Preserves cached RGB values.
- Forces the next Send to encode.

## No-DMA SPI option

If the project cannot use DMA, enable:

```text
WS2812_ENABLE_SPI_FALLBACK=1
```

Configure SPI as master, 8-bit, MSB first, mode 0, 2.4 MHz and connect MOSI to the LED data input. Then use:

```c
WS2812_InitSPI(1);
WS2812_SetLED(0, 0, 64, 255);
WS2812_SendSPI(&hspi1);
```

This path does not require the timer or DMA setup. It blocks for the frame and does not use the DMA interrupt. See [Hardware Setup](HARDWARE.md#spi-no-dma-transport).

## First-frame check

If the first frame fails:

1. Confirm `WS2812_Init()` does not reach `Error_Handler()`.
2. Confirm the timer channel is routed to the LED pin.
3. Confirm the DMA IRQ handler and handle.
4. Confirm the timer produces 800 kHz.
5. Test with the safe default profile and one LED.
6. Check common ground and LED supply.
7. If using byte DMA, confirm the target DMA zero-extends into the halfword CCR.

See [Troubleshooting](TROUBLESHOOTING.md) for specific symptoms.

## Next

- [API reference](API.md)
- [Configuration](CONFIGURATION.md)
- [Examples](EXAMPLES.md)
