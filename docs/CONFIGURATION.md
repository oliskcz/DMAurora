# Configuration

Configuration is done with compiler definitions. Apply them project-wide, before `ws2812.h` is included.

## Capacity and active count

| Macro | Default | Description |
|---|---:|---|
| `WS2812_MAX_LEDS` | 16 | Static capacity |
| `WS2812_FIXED_LED_COUNT` | 0 | Optional compile-time fixed count |
| `WS2812_LED_COUNT` | alias | Deprecated legacy capacity/count |

`WS2812_Init(count)` selects the active count at runtime. It must be between 1 and `WS2812_MAX_LEDS`.

Approximate driver RAM:

| Capacity | Halfword DMA | Byte DMA |
|---:|---:|---:|
| 1 | 219 B | 115 B |
| 2 | 272 B | 168 B |
| 4 | 378 B | 274 B |
| 8 | 590 B | 318 B |
| 16 | 1,017 B | 550 B |

A nonzero `WS2812_FIXED_LED_COUNT` specializes the encoder and DMA length. `WS2812_Init()` then accepts only that count.

## Board timing

| Clock | PSC | ARR | `WS2812_PWM_HIGH_0` | `WS2812_PWM_HIGH_1` |
|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 3 | 6 |
| 48 MHz | 0 | 59 | 18 | 36 |
| 64 MHz | 0 | 79 | 24 | 48 |

The 48 MHz values are the defaults. Set the values for the actual timer clock.

| Macro | Default |
|---|---:|
| `WS2812_PWM_HIGH_0` | 18 |
| `WS2812_PWM_HIGH_1` | 36 |
| `WS2812_RESET_SLOTS` | 80 |
| `WS2812_LEADING_SLOTS` | 0 |

`WS2812_RESET_SLOTS` must be at least 44. Halfword mode requires an even leading-slot count.

## Timer and DMA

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

On STM32G0, set the DMA handle to `hdma_tim3_up`. For Channel7, use:

```text
WS2812_DMA_INSTANCE=DMA1_Channel7
WS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn
```

### Initialization ownership

| Macro | Default | Description |
|---|---:|---|
| `WS2812_INIT_GPIO` | 1 | Configure LED pin alternate function |
| `WS2812_INIT_DMA_CONFIG` | 1 | Program DMA fields and call `HAL_DMA_Init()` |
| `WS2812_INIT_DMA_CLOCK` | 1 | Enable DMA1 clock |
| `WS2812_INIT_DMA_IRQ` | 1 | Set DMA IRQ priority and enable it |
| `WS2812_DMA_IRQ_PRIORITY` | 0 | DMA IRQ priority |
| `WS2812_DMA_IRQ_SUBPRIORITY` | 0 | DMA IRQ subpriority |

When any of these is 0, CubeMX/MSP must provide that setup. Low-overhead profiles default DMA configuration, clock and IRQ initialization to 0.

## Runtime handles

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

Adds:

```c
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
```

The application must configure timer, GPIO AF, DMA channel, DMA clock and IRQ. In this mode:

- `WS2812_InitWithHandles()` selects the handles.
- `WS2812_Init(count)` then changes only the active count.
- Initialization does not call `HAL_GPIO_Init`, `HAL_DMA_Init` or enable NVIC.
- The runtime object does not require compile-time timer or DMA handle symbols.

## SPI no-DMA fallback

```text
WS2812_ENABLE_SPI_FALLBACK=1
```

Adds:

```c
void WS2812_InitSPI(uint16_t led_count);
HAL_StatusTypeDef WS2812_SendSPI(SPI_HandleTypeDef *spi);
```

The SPI transport uses the same cached LED data but does not use the timer, DMA or DMA interrupt. It calls blocking `HAL_SPI_Transmit()`.

| Setting | Required |
|---|---|
| SPI role | Master |
| Data size | 8-bit |
| Bit order | MSB first |
| Clock mode | CPOL=0, CPHA=0 |
| Clock | 2.4 MHz |
| MOSI | LED data input |
| SCK | Not connected to the LED |
| DMA | Disabled |

Each WS2812B bit is encoded as three SPI bits: `100` for 0 and `110` for 1. Leading and reset slots are encoded as zero bits.

| Macro | Default | Description |
|---|---:|---|
| `WS2812_SPI_TIMEOUT_MS` | 20 | Timeout passed to `HAL_SPI_Transmit()` |

The SPI path needs `stm32xx_hal_spi.c` and a suitable SPI clock. Its static transmit buffer is `ceil((leading + 24*MAX_LEDS + reset) * 3 / 8)` bytes when the fallback is compiled.

Do not use `Send()` and `SendSPI()` concurrently. `InitSPI()` does not initialize timer/DMA hardware.

## Encoding

| Macro | Default | Description |
|---|---:|---|
| `WS2812_USE_BYTE_DMA` | 0 | Byte memory to halfword peripheral DMA |
| `WS2812_ENABLE_DIRTY_SKIP` | 1 | Skip re-encoding unchanged frames |
| `WS2812_ENABLE_SETTER_COMPARE` | 1 | Equal setter values leave the frame clean |
| `WS2812_ENCODER_NIBBLE_LUT` | 0 | Packed 16-entry nibble LUT |
| `WS2812_ENCODER_UNROLL` | 0 | Unroll the three colour iterations |
| `WS2812_ENCODER_FRAME` | 2 safe / 0 profiles | Encoder loop layout |
| `WS2812_INIT_CLEAR_UNROLL` | 2 safe / 1 profiles | Reset clearing stores per Init loop |
| `WS2812_ENABLE_DSB` | 1 | DSB before starting DMA |

Byte DMA requires MSP or the driver to use MSIZE=BYTE and PSIZE=HALFWORD. It has not been verified on hardware here.

## Safety

| Macro | Default | Description |
|---|---:|---|
| `WS2812_VALIDATE_TIMING` | 1 | Validate timer configuration at Init |
| `WS2812_REQUIRE_EXCLUSIVE_TIM3` | 1 | Reject other channels and active update DMA |
| `WS2812_SAFE_RESTART` | 1 | Reset timer/DMA to a known state before sending |
| `WS2812_USE_DIRECT_TIM_START` | 0 | Direct CCER/CR1 start and stop |
| `WS2812_ENABLE_BUSY_GUARD` | 1 | Reject re-entrant Send |
| `WS2812_ENABLE_DMA_ERROR_HANDLER` | 1 | Report DMA transfer errors |
| `WS2812_CHECK_DMA_CALLBACK` | 1 | Check callback handle identity |
| `WS2812_START_FAILURE_CLEANUP` | 1 | Abort DMA after PWM-start failure |
| `WS2812_ASSUME_INITIALIZED` | 0 | Remove the pre-Init Send guard |
| `WS2812_WAIT_EVENT` | 1 | Use WFE while waiting for DMA |
| `WS2812_WAIT_WFI` | alias | Legacy alias for `WS2812_WAIT_EVENT` |
| `WS2812_SEND_TIMEOUT_MARGIN_MS` | 0 | Optional timeout margin |

The runtime-count + frame-encoder build rejects `WS2812_ASSUME_INITIALIZED=1` because a zero count could underflow the encoder loop.

The timeout requires a running `HAL_GetTick()` and a wake source.

## Optional helpers

| Macro | Default | Description |
|---|---:|---|
| `WS2812_ENABLE_LEGACY_INIT` | 1 | Compile `WS2812_InitDefault()` |
| `WS2812_ENABLE_HUETORGB` | 1 | Compile `HueToRGB()` and `WS2812_Example1()` |
| `WS2812_Example1_SPEED` | 10 | Demo delay is `50 / speed` ms |

## Profiles

Define at most one profile macro.

### `WS2812_PROFILE_COMPACT`

- MAX=8
- Direct start/stop
- Timing and exclusive validation enabled
- Safe restart, busy/error guards and callback check disabled
- GPIO initialization enabled
- DMA configuration/clock/IRQ disabled
- Hue, legacy Init, dirty skip, WFE and DSB enabled

### `WS2812_PROFILE_BALANCED`

- MAX=8
- HAL start/stop
- Timing/exclusive validation disabled
- GPIO and DMA setup reused from MSP
- Safe restart and guard checks disabled
- Hue, demo and legacy Init disabled
- Pair encoder with colour unrolling
- Dirty skip, WFE, DSB and pre-Init guard enabled

### `WS2812_PROFILE_FASTEST`

Same low-overhead setup as Balanced, with:

- Direct start/stop
- Packed nibble encoder
- Maximum=8

### `WS2812_PROFILE_SMALLEST`

Same low-overhead setup as Balanced, with:

- Direct start/stop
- Pair encoder without colour unrolling
- Maximum=8

### Safe defaults

No profile macro:

- MAX=16
- HAL start/stop
- Timing/exclusive validation
- Safe restart
- GPIO and DMA initialization
- Busy/error guards
- Callback identity check
- Start-failure cleanup
- Hue and legacy helpers
- Dirty skip, WFE, DSB, pre-Init guard

## Example configurations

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

Runtime handles:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
WS2812_MAX_LEDS=4
WS2812_PWM_HIGH_0=24
WS2812_PWM_HIGH_1=48
```

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, 1);
```
