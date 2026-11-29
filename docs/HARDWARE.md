# Hardware setup

The driver is generic across STM32 HAL families. STM32C0 and STM32G0 are the tested configurations. Other STM32 devices use the same requirements with their own timer, DMA, GPIO and interrupt mapping.

The driver generates one WS2812B slot per timer update. DMA writes the next compare value into the timer CCR register.

```text
TIM update -> DMA request -> CCR = next slot -> LED data pin
```

## Timer requirements

The default configuration uses TIM3. A runtime-handle build can use another PWM-capable timer.

| Requirement | Value |
|---|---|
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

The selected timer must be dedicated to the LED driver. Do not use another channel, the update DMA, the counter, ARR/PSC or EGR register from other code.

## Timing values

The slot rate is:

```text
timer_clock / ((PSC + 1) * (ARR + 1)) = 800 kHz
```

Common configurations:

| Timer clock | PSC | ARR | Compare 0 | Compare 1 |
|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 3 | 6 |
| 48 MHz | 0 | 59 | 18 | 36 |
| 64 MHz | 0 | 79 | 24 | 48 |

The compare values produce approximately 30% and 60% duty cycles.

C0 project: TIM3 CH3. G0 project: TIM3 CH4.

Other timer clocks and PSC/ARR combinations are supported if they produce 800 kHz and valid duty cycles.

## DMA requirements

| Setting | Value |
|---|---|
| Direction | Memory to peripheral |
| Request | Timer update event |
| Source | Internal PWM slot buffer |
| Destination | Selected timer CCR |
| Peripheral increment | Disabled |
| Memory increment | Enabled |
| Peripheral size | Halfword |
| Memory size | Halfword by default |
| Memory size with `WS2812_USE_BYTE_DMA=1` | Byte |
| Mode | Normal |
| Interrupt | Enabled |

Byte mode sends one byte per PWM slot. The DMA must zero-extend it into the 16-bit CCR. Confirm this behavior on the target DMA; it has not been scope-verified here.

## DMA mappings

| MCU / DMA | Handle | IRQ |
|---|---|---|
| C0 DMA1 Channel1 | `hdma_tim3_ch3` | `DMA1_Channel1_IRQn` |
| G0 DMA1 Channel1 | `hdma_tim3_up` | `DMA1_Channel1_IRQn` |
| G0 DMA1 Channel7 | `hdma_tim3_up` | `DMA1_Ch4_7_DMAMUX1_OVR_IRQn` |

STM32G0 has no `DMA1_Channel7_IRQn`.

The interrupt handler must pass the same DMA handle to HAL:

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

If the handler uses a different handle, `WS2812_Send()` will not see completion.

## GPIO

The selected timer channel must be connected to the LED data pin through its alternate function.

Default labels:

```c
WS2812B_GPIO_Port
WS2812B_Pin
GPIO_AF1_TIM3
```

Low-overhead profiles expect CubeMX `HAL_TIM_MspPostInit()` to configure the pin. Override `WS2812_GPIO_PORT`, `WS2812_GPIO_PIN` and `WS2812_GPIO_AF` if needed.

## Reset timing

Reset is part of the DMA stream:

```text
leading low slots | LED data | reset low slots
```

The driver reserves two slots for the timer pipeline. With `WS2812_RESET_SLOTS=80`, at least 78 slots are low, approximately 97.5 µs.

| Reset slots | Guaranteed low | Approx. time |
|---:|---:|---:|
| 44 | 42 | 52.5 µs |
| 80 | 78 | 97.5 µs |
| 232 | 230 | 287.5 µs |
| 280 | 278 | 347.5 µs |

Classic WS2812B generally works with 80. Longer-reset variants need a larger value.

## Frame time

```text
slots = leading + 24 * active_leds + reset
time  = slots * 1.25 us
```

With 80 reset slots and no leading slots:

| LEDs | Frame time |
|---:|---:|
| 1 | 130 µs |
| 2 | 160 µs |
| 4 | 220 µs |
| 8 | 340 µs |

`Send()` blocks for the frame time. Application delays are separate.

## Wiring

- Connect MCU ground and LED supply ground.
- Use a supply rated for the chain current.
- Add local bulk capacitance near the strip.
- Keep the data wire short.
- Use a level shifter if the MCU output does not meet the strip input threshold.
- Add power injection for long or high-current strips.
- Do not use an RGBW strip with this driver.
- Do not hot-plug the data line.

This repository has no physical wiring validation or scope captures; these are general WS2812B integration requirements.

## Runtime timer selection

With runtime handles enabled, any compatible timer can be passed to:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, count);
```

The application must supply the timer update DMA, GPIO alternate function, clock and IRQ. Advanced timers such as TIM1 also require their main output; the direct-start path enables it, and HAL start handles it through the HAL.

## SPI no-DMA transport

The optional SPI fallback does not use the timer or DMA. It encodes each WS2812B bit into three SPI bits and calls blocking `HAL_SPI_Transmit()`.

A timer-update interrupt is not a practical fallback at this rate: 800 kHz leaves 10 CPU cycles per slot on an 8 MHz Cortex-M0+, which is not enough for interrupt entry, selection of the next slot and exit. SPI generates the bitstream in hardware.

```text
WS2812B 0 = 100
WS2812B 1 = 110
```

At 2.4 MHz, one three-bit group lasts 1.25 µs.

| SPI setting | Value |
|---|---|
| Role | Master |
| Data size | 8-bit |
| Bit order | MSB first |
| Clock mode | CPOL=0, CPHA=0 |
| Clock | 2.4 MHz |
| MOSI | LED data input |
| SCK | Not connected to the LED |
| NSS | Keep asserted; the LED does not use it |
| DMA | Disabled |

Reset and leading intervals are produced by zero SPI bits. The final byte is padded with zeros so MOSI returns low.

SPI clock accuracy affects the generated WS2812B timings. Choose a prescaler/clock that gets as close to 2.4 MHz as possible and verify the output on the target.

The fallback needs `stm32xx_hal_spi.c`. It is independent of the timer/DMA setup, but it blocks for the full frame.

## Limitations

- One chain per driver instance.
- Three bytes per RGB LED; no RGBW.
- 800 kHz only.
- One timer channel and one update DMA channel per driver.
- No multi-strip synchronization.
- No hardware validation in this repository.
