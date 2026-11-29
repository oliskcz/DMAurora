# Hardware setup

This page explains the timer, DMA, IRQ and wiring requirements behind the API. Use [Getting Started](GETTING_STARTED.md) for step-by-step CubeMX setup.

**Contents**

- [Signal path](#signal-path)
- [Supported MCU configurations](#supported-mcu-configurations)
- [Timer rules](#timer-rules)
- [DMA rules](#dma-rules)
- [Interrupt routing](#interrupt-routing)
- [GPIO and electrical wiring](#gpio-and-electrical-wiring)
- [Reset timing](#reset-timing)
- [Leading slots](#leading-slots)
- [Frame-time formula](#frame-time-formula)
- [Colour order](#colour-order)
- [Limitations](#limitations)

---

## Signal path

```text
WS2812_SetLED / SetBrightness
            │
            ▼
      cached RGB + brightness
            │
            ▼
      slot encoder (GRB bits)
            │
            ▼
      pwm_data[] static buffer
            │
        DMA request
            │
            ▼
TIM3 update ───────> CCR compare register ───────> LED data pin
```

One timer update produces one 1.25 µs PWM slot. Twenty-four slots make one LED. The reset tail is simply additional low slots in the same DMA buffer.

---

## Supported MCU configurations

### STM32C031

| Item | Value |
|---|---|
| Timer | TIM3 |
| Channel | CH3 |
| Timer clock | 8 MHz |
| PSC | 0 |
| ARR | 9 |
| Slot rate | 800 kHz |
| Compare 0 | 3 |
| Compare 1 | 6 |
| DMA request | TIM3 update |
| DMA handle | `hdma_tim3_ch3` |
| DMA channel | `DMA1_Channel1` |
| IRQ | `DMA1_Channel1_IRQn` |

### STM32G071

| Item | Value |
|---|---|
| Timer | TIM3 |
| Channel | CH4 |
| Timer clock | 64 MHz |
| PSC | 0 |
| ARR | 79 |
| Slot rate | 800 kHz |
| Compare 0 | 24 |
| Compare 1 | 48 |
| DMA request | TIM3 update |
| DMA handle | `hdma_tim3_up` |
| DMA channel | `DMA1_Channel1` or `DMA1_Channel7` |
| IRQ | `DMA1_Channel1_IRQn` or `DMA1_Ch4_7_DMAMUX1_OVR_IRQn` |

### Using another timer at runtime

The tables above are the verified default integrations. To use a timer object created by the application, enable:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

and call:

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, led_count);
```

Any PWM-capable STM32 timer with the selected channel can be supplied if:

- its update event is routed to the supplied DMA handle
- the DMA is configured for the timer update request
- PSC/ARR produce 800 kHz
- the selected channel is PWM mode 1, active high, with compare preload
- the GPIO alternate function is already configured
- the timer is dedicated to this driver

C0/G0 expose one APB timer-clock domain in the validation path. Advanced timers such as TIM1 need their main output enabled; the driver’s direct-start path does that automatically. HAL start uses the HAL behavior.

Runtime handles do not change the electrical requirements on the LED data pin.

### Generic verified timing basis

| Clock | PSC | ARR | Compare 0 | Compare 1 |
|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 3 | 6 |
| 48 MHz | 0 | 59 | 18 | 36 |
| 64 MHz | 0 | 79 | 24 | 48 |

The driver does not require PSC=0 or these exact ARR values. It requires an 800 kHz slot rate and compares in the valid duty bands. The safe validator checks the actual system/APB clock and timer values.

---

## Timer rules

The compile-time default uses TIM3 as a dedicated PWM source. A runtime-handle build can select another timer, but the same restrictions apply to that timer.

### Required

- PWM mode 1
- Compare preload enabled
- Active-high output
- Edge-aligned up counting
- Internal clock
- No slave mode
- No external clock
- No one-pulse mode
- No update disable
- No OCxREF clear input
- No fast-mode output

### Why compare preload is required

DMA writes one CCR value per timer update. The compare preload register gives the timer a defined point at which the new compare becomes active. Without preload, a CCR write can take effect mid-slot and distort the LED pulse.

### Required compare duty range

For safe validation:

| Bit | Duty | Default ratio |
|---|---:|---:|
| 0 | 20–40% | 30% |
| 1 | 50–70% | 60% |

The compare is a count within `ARR + 1`. Example: ARR=9 gives 10 timer ticks per slot; compare 3 means 30% and compare 6 means 60%.

When validation is disabled, the driver still uses the configured compare values; it just does not check them.

### The selected timer must be exclusive

Do not use:

- Another PWM channel on the selected timer
- The selected timer as a general timebase
- Its update DMA for another peripheral
- Its slave/trigger mode
- Another interrupt user writing its CCER, ARR, PSC, CNT or EGR

Safe restart resets CNT and issues an update event, so even a “different channel” can be disturbed. This applies to the compile-time default and to any runtime-supplied timer.

---

## DMA rules

The driver drives the selected timer’s **CCR** from memory through its **update** request. The compile-time default is TIM3_UP.

| Setting | Required |
|---|---|
| Direction | Memory to peripheral |
| Request | `DMA_REQUEST_TIM3_UP` |
| Source | `pwm_data[]` |
| Destination | Active timer CCR |
| Peripheral increment | Disabled |
| Memory increment | Enabled |
| Peripheral size | Halfword |
| Memory size | Halfword by default; byte with `WS2812_USE_BYTE_DMA=1` |
| Mode | Normal |
| Transfer length | Leading + 24×count + reset slots |
| IRQ | Enabled while Send waits |

### Why PSIZE is always halfword

CCR is a 16-bit register. Byte mode keeps the peripheral side halfword and changes only the memory side. The DMA must zero-extend each byte into the halfword CCR. A packing transfer mode would combine two slots into one write and is incompatible.

### Normal mode versus circular

Use normal mode. The driver starts one transfer per Send and waits for completion. Circular mode would keep repeating the reset/pixels and break framing semantics.

### DMA ownership

| Profile class | Owner of channel initialization |
|---|---|
| Safe | Driver |
| Low-overhead | CubeMX/MSP |
| Low-overhead + `WS2812_INIT_DMA_CONFIG=1` | Driver |

All profiles install callbacks and link the DMA handle to the selected timer’s update event at Init.

---

## Interrupt routing

`WS2812_Send()` waits for DMA completion. The interrupt must reach the driver handle.

### C0 / G0 Channel1

```c
void DMA1_Channel1_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_ch3);   /* G0 uses hdma_tim3_up */
}
```

### G0 Channel7

```c
void DMA1_Ch4_7_DMAMUX1_OVR_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_up);
}
```

### Common IRQ faults

| Fault | Result |
|---|---|
| Wrong handle passed | Driver waits forever |
| IRQ not enabled | Driver waits forever |
| Vector name mismatch | Link uses default handler; waits forever |
| Higher-priority code blocks forever | DMA may finish but Send cannot return |
| `DMA1_Channel7_IRQn` used on G0 | Compile error/undefined vector |
| DMA start fails | `Error_Handler()` |

Low-overhead profiles do not enable the IRQ or set its priority. CubeMX must enable it.

### Interrupt priority

Safe defaults use priority 0/subpriority 0. Adjust `WS2812_DMA_IRQ_PRIORITY` if other real-time interrupts must preempt the wait. Avoid making a handler that blocks on the LED driver.

---

## GPIO and electrical wiring

### Data pin

The LED data pin must be connected to the timer channel alternate function, not to a GPIO bit-banged output.

Defaults:

```c
WS2812_GPIO_PORT   /* WS2812B_GPIO_Port */
WS2812_GPIO_PIN    /* WS2812B_Pin */
WS2812_GPIO_AF     /* GPIO_AF1_TIM3 */
```

Override these macros when the generated labels differ.

### Power and ground

General WS2812B guidance:

- Join MCU ground and LED supply ground.
- Use a 5 V supply sized for the full chain current.
- Add local bulk capacitance near the strip.
- Add a small series resistor in the data line if the board design calls for it.
- Avoid hot-plugging the LED data line.
- Use a level shifter if the 3.3 V data high level does not meet the strip’s input threshold.
- Inject power along long strips to avoid voltage drop and colour shift.
- Do not power high-current chains from the MCU board regulator.

These are general wiring rules, not measured claims from this workspace.

### First-pixel corruption

If only the first LED shows wrong colours:

- Verify the GPIO is in the timer alternate function.
- Confirm compare preload is enabled.
- Check compare values.
- Enable safe restart if a previous interrupted frame could leave a high pulse.
- Try reset slots 80 even if a shorter value works on a bench.
- Check data-line ringing and grounding.

---

## Reset timing

The driver includes reset as low slots in the DMA stream. It does not use a blocking 1 ms delay.

```text
leading low slots | pixel data slots | reset low slots
                                      └── 80 slots by default
```

Each slot is 1.25 µs. Because the last data bit and timer pipeline can make one nominal reset slot unusable as an extra low interval, the driver guarantees:

```text
guaranteed reset lows = max(0, RESET_SLOTS - 2)
```

The default 80 slots guarantee 78 low slots, approximately 97.5 µs.

| `RESET_SLOTS` | Raw low time | Guaranteed low slots | Approx. guaranteed |
|---:|---:|---:|---:|
| 44 | 55.0 µs | 42 | 52.5 µs |
| 80 | 100.0 µs | 78 | 97.5 µs |
| 232 | 290.0 µs | 230 | 287.5 µs |
| 280 | 350.0 µs | 278 | 347.5 µs |

Use 80 for classic WS2812B. Increase for strips that require a longer latch/reset. There is no single universal value for every “WS2812B-compatible” variant.

---

## Leading slots

Leading low slots insert delay before pixel data:

```text
LEADING_SLOTS=0: pixel 0 starts immediately
LEADING_SLOTS=2: two low slots first
```

Rules:

- Halfword DMA requires an even leading count.
- Byte DMA does not require even leading, but even values keep natural alignment.
- Leading slots remain low and are never treated as cached LED data.
- Increase leading slots only when a specific receiver or repeater needs pre-data low time.

---

## Frame-time formula

```text
slots     = LEADING_SLOTS + 24 * active_led_count + RESET_SLOTS
wire_time = slots * 1.25 us
```

Examples with reset=80 and leading=0:

| LEDs | Slots | Wire time |
|---:|---:|---:|
| 1 | 104 | 130 µs |
| 2 | 128 | 160 µs |
| 3 | 152 | 190 µs |
| 4 | 176 | 220 µs |
| 8 | 272 | 340 µs |
| 16 | 464 | 580 µs |

`Send()` blocks for at least this wire time, plus CPU setup and any application delay. It does not add a trailing `HAL_Delay`.

---

## Colour order

The API accepts:

```c
WS2812_SetLED(index, red, green, blue);
```

WS2812B transmits:

```text
green, red, blue
```

Do not pre-swap channels. Common mistakes:

| API call | Result on a WS2812B |
|---|---|
| `SetLED(0, 255, 0, 0)` | Red |
| `SetLED(0, 0, 255, 0)` | Green |
| `SetLED(0, 0, 0, 255)` | Blue |
| `SetLED(0, 255, 255, 0)` | Yellow |

An RGBW strip or different colour-order variant is not supported by this driver. Do not use a 4-byte/pixel mode with this API.

---

## Limitations

- Only one strip/timer channel per driver instance.
- The compile-time default uses TIM3; runtime handles can select another supported PWM timer.
- WS2812B-style 800 kHz data, three bytes per LED.
- No RGBW white channel.
- No 400 kHz mode.
- No power estimation.
- No gamma correction.
- No DMA circular/buffered double frame.
- No multi-strip synchronization.
- Byte DMA still needs target zero-extension verification.
- No physical scope validation was performed in this workspace.

For a multi-strip design, use additional dedicated timer/DMA resources and separate driver instances (this source is single-instance), or an MCU with suitable extra peripherals.

---

Next: [Examples](EXAMPLES.md) · [Performance](PERFORMANCE.md) · [Troubleshooting](TROUBLESHOOTING.md)
