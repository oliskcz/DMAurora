# Troubleshooting and FAQ

Start with the symptom table, then open the matching section. Use the safe build and one LED for first bring-up whenever possible.

**Contents**

- [Quick symptom table](#quick-symptom-table)
- [Nothing lights](#nothing-lights)
- [First LED shows garbage](#first-led-shows-garbage)
- [Only the first LED changes](#only-the-first-led-changes)
- [Colours are wrong](#colours-are-wrong)
- [Last LED flickers or frames merge](#last-led-flickers-or-frames-merge)
- [Send never returns](#send-never-returns)
- [Init enters Error_Handler](#init-enters-error_handler)
- [DMA error](#dma-error)
- [Runtime count problems](#runtime-count-problems)
- [Hue or legacy functions are missing](#hue-or-legacy-functions-are-missing)
- [RAM or flash is too large](#ram-or-flash-is-too-large)
- [Flicker, noise or brownout](#flicker-noise-or-brownout)
- [FAQ](#faq)
- [Minimal debug checklist](#minimal-debug-checklist)

---

## Quick symptom table

| Symptom | Check first |
|---|---|
| No LEDs light | GPIO AF, 5 V supply, ground, `Init` called, DMA IRQ |
| First LED random colour | Reset/preload, GPIO AF, safe restart, compare values |
| First LED correct, rest wrong | Active count, DMA length, reset slots |
| All colours swapped | API takes RGB; do not pre-swap for GRB |
| Last LED flickers | Increase reset slots, power/ground |
| Send hangs | DMA IRQ vector/handle, interrupts, timeout |
| Init traps | Timer clock/ARR/PSC, channel, PWM mode, preload, duty |
| LEDs update once then stop | DMA not re-armed, IRQ not running, Send not called |
| Random flicker | Power injection, ground, level shifting, shared TIM3 |
| Count change shows stale LEDs | Re-init count, set all active LEDs, reset tail length |
| Compile error on `WS2812_Init()` | Old zero-argument source; call `WS2812_InitDefault()` |
| Link error on `DMA1_Channel7_IRQn` | G0 has only the shared CH4–7 IRQ |
| `HueToRGB` undefined | Profile disabled it; compile with `WS2812_ENABLE_HUETORGB=1` |
| Too much RAM | Reduce `MAX_LEDS`, consider byte DMA |
| Too much flash | Balanced/Smallest profile, disable Hue/legacy |

---

## Nothing lights

### Checklist

1. Is `WS2812_Init(count)` called after all `MX_*_Init()` functions?
2. Does the selected timer channel drive the physical data pin through its alternate function?
3. Is the LED supply powered and rated for the chain current?
4. Is MCU ground connected to LED supply ground?
5. Does `WS2812_Send()` return?
6. Does the data pin show activity during Send?
7. Is the DMA IRQ enabled and routed to the correct handle?
8. Is the LED strip actually WS2812B-compatible at 800 kHz?

### Minimal test

Use the safe profile, one LED, and a known colour:

```c
WS2812_Init(1);
WS2812_SetLED(0, 16, 0, 0);
WS2812_Send();
```

Start with low brightness/colour to avoid a surprising full-power flash.

### Debugging by profile

| Profile | GPIO configured? | DMA configured? | IRQ enabled? |
|---|---|---|---|
| Safe | Yes | Yes | Yes |
| Compact | Yes | No | No |
| Balanced | No | No | No |
| Fastest | No | No | No |
| Smallest | No | No | No |

Low-overhead profiles assume CubeMX already configured the pin and DMA, enabled the DMA clock and enabled the IRQ. If in doubt, test with the safe profile first.

---

## First LED shows garbage

Symptom: the first pixel receives a shortened, widened or shifted pulse.

### Likely causes

- Compare preload disabled
- Wrong compare values for the period
- Wrong timer channel
- GPIO alternate function wrong
- Previous interrupted transfer left CCR/CNT non-zero
- Fast mode enabled
- OCxREF clear configured
- Data line ringing or poor ground

### Fix order

1. Enable safe validation and safe restart.
2. Set the exact PSC/ARR/compare values from [Hardware Setup](HARDWARE.md#supported-mcu-configurations).
3. Enable compare preload.
4. Disable OCxREF clear, fast mode, slave mode and external clock.
5. Verify the timer channel is actually routed to the LED pin.
6. Probe the first pulses.

If the safe validator accepts the timer and the first LED is still wrong, the remaining causes are usually electrical or GPIO routing rather than encoder data.

---

## Only the first LED changes

The first pixel is correct but subsequent pixels do not update.

### Checks

- `WS2812_Init(count)` count matches the physical chain.
- Setters use indices below the active count.
- DMA transfer length is `leading + 24*count + reset`.
- Reset slots are not so short that the next frame merges.
- The DMA source buffer is not being modified outside the driver.
- TIM3 update DMA is not shared.

### After a count shrink/grow

```c
WS2812_Init(4);
/* set all four LEDs */
WS2812_Send();

WS2812_Init(2);      /* now only 0 and 1 transmit */
WS2812_Send();
```

Old LEDs beyond the active count are not included. The active reset tail is cleared at Init so old data cannot leak as reset slots.

### Set the whole active frame

After growing, set all active indices to a defined value:

```c
for (uint8_t i = 0; i < WS2812_GetLedCount(); i++)
{
    WS2812_SetLED(i, 0, 0, 0);
}
```

---

## Colours are wrong

### Red/green swapped

The API takes RGB:

```c
WS2812_SetLED(0, red, green, blue);
```

The driver emits GRB. Do not swap the arguments yourself. If red and green are still swapped, the strip or wiring may use a different order; this driver is fixed to WS2812B GRB.

### Only blue appears / dim colours

- Check the data high level; 3.3 V may be marginal for a 5 V strip.
- Check supply voltage drop.
- Confirm no RGBW strip is connected.
- Confirm DMA memory size matches the compile mode.

### Brightness seems off

Brightness uses `(value * (level + 1)) >> 8`, without gamma. A brightness value of 128 is linear half scale, which often looks brighter than “half” to the eye. Apply gamma in the application if needed.

### Colour crashes when changing count

`Init()` preserves cached RGB but resets brightness. Re-set brightness and every new LED after growing.

---

## Last LED flickers or frames merge

The reset/low tail may be too short for that strip.

Increase:

```text
WS2812_RESET_SLOTS=80
```

already the default. If the strip needs longer:

```text
WS2812_RESET_SLOTS=232
```

or as required by its datasheet.

### Also check

- A new frame is not started before the previous wire time ends.
- Power and ground are stable at the far end.
- Long data lines are buffered correctly.
- The data line is not shared with another peripheral.

The driver never stops DMA early to make reset; reset slots are part of the stream.

---

## Send never returns

`WS2812_Send()` waits for the DMA completion callback. A missing callback is a permanent wait unless a timeout is configured.

### Check the IRQ vector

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

### Check IRQ enable

- Low-overhead profiles do not enable it.
- CubeMX must check the DMA IRQ.
- Verify `HAL_NVIC_EnableIRQ()` is reached.
- Verify no code disables interrupts for a long period.

### Check handle identity

The callback handle must exactly match `WS2812_DMA_HANDLE`. Passing a different handle to `HAL_DMA_IRQHandler()` does not complete this driver.

### Add a timeout

```text
WS2812_SEND_TIMEOUT_MARGIN_MS=2
```

Timeout requires a running `HAL_GetTick()`. If SysTick is stopped, timeout cannot fire.

### WFE assumptions

The wait uses WFE. Interrupts must be able to wake the CPU. `WS2812_WAIT_WFI` is only a legacy alias for the same setting; it does not select WFI.

---

## Init enters Error_Handler

Read the breakpoint location and the condition. Enable safe defaults during diagnosis.

### Count errors

| Count | Cause |
|---|---|
| 0 | Invalid; select at least one LED |
| > `MAX_LEDS` | Capacity too small |
| Not equal to `FIXED_LED_COUNT` | Fixed build rejects other counts |

### Timer errors

- `SystemCoreClock` not updated by the project
- APB1 divider not what the driver reads from RCC
- PSC/ARR do not produce 800 kHz
- Compare values outside duty range
- Wrong channel
- Compare preload off
- Fast mode on
- PWM mode not 1
- Polarity low
- Slave/external clock enabled
- OPM/UDIS/center/down-counting enabled
- Update DMA already enabled
- Own channel/counter already active

### Exclusive failure

Another TIM3 channel is enabled, or update DMA is active. Release the shared resource or recheck the timer architecture. Sharing TIM3 is unsupported.

### DMA failure

`HAL_DMA_Init()` failed. In low-overhead profiles this call is skipped; check that the selected MSP configuration is valid.

### GPIO labels

If `WS2812B_GPIO_Port` or `WS2812B_Pin` does not exist, override `WS2812_GPIO_PORT` and `WS2812_GPIO_PIN` or disable driver GPIO initialization when MSP owns it.

---

## DMA error

The driver calls `Error_Handler()` after waiting when the DMA error callback runs.

Check:

- DMA handle and channel match TIM3_UP.
- Memory/peripheral widths match byte/halfword mode.
- Source/destination alignments are legal.
- The selected DMA channel is not also used by another peripheral.
- DMA clock is enabled.
- Transfer length is within the channel’s counter range.
- The peripheral request is TIM3_UP, not CC3/CC4.

Low-overhead profiles may disable error handling. If an error occurs there, the driver may block or silently fail.

---

## Runtime count problems

### New count is ignored

`WS2812_MAX_LEDS` is capacity, not a fixed count. Check:

- `WS2812_Init(count)` was called.
- count is within capacity.
- The build is not using a different fixed count.
- Error_Handler was not reached silently.

### LEDs past the old count remain dark

Set their colours after growing. Until set, they retain cached values that are often zero from startup.

### Brightness changed unexpectedly

Init resets all brightness values to 255 by design.

### Old LEDs show a partial frame

Use safe restart if frames can be interrupted, or reinitialize before changing count. Ensure all active LEDs are set for a complete picture.

---

## Hue or legacy functions are missing

### `HueToRGB` / `WS2812_Example1`

Balanced, Fastest and Smallest set:

```text
WS2812_ENABLE_HUETORGB=0
```

Enable explicitly:

```text
WS2812_ENABLE_HUETORGB=1
```

This increases flash.

### `WS2812_InitDefault`

Balanced, Fastest and Smallest disable legacy Init. Enable:

```text
WS2812_ENABLE_LEGACY_INIT=1
```

Or migrate calls to `WS2812_Init(count)`.

### Compile error: too few arguments to `WS2812_Init`

Generated source still uses the old zero-argument API. Options:

```c
WS2812_InitDefault();          /* keep legacy call style */
```

or:

```c
WS2812_Init(WS2812_LED_COUNT); /* explicit runtime count */
```

or update to a literal count.

---

## RAM or flash is too large

### RAM

1. Reduce `WS2812_MAX_LEDS` to the actual maximum.
2. Try byte DMA if the target DMA supports zero-extension.
3. Avoid capacity 16 for a one-LED product.

### Flash

1. Balanced instead of safe.
2. Smallest if CPU is less important.
3. Disable Hue/demo and legacy Init.
4. Avoid the nibble LUT unless CPU needs it.
5. Reduce capacity; Init loops and buffers may shrink.
6. Consider LTO as a whole-project change.

### Stack

Per-function stack values are not peak stack. Add HAL/interrupt margin. See [Performance](PERFORMANCE.md#stack-interpretation).

---

## Flicker, noise or brownout

### Power

- Supply sized for peak current, not average colour.
- Inject power at intervals on long strips.
- Common ground is mandatory.
- Bulk capacitance near the strip helps current transients.

### Data integrity

- Keep data wires short.
- Use a series resistor if appropriate for the board.
- Use a level shifter when the MCU high level is marginal.
- Avoid running data beside high-current switching lines.
- Do not hot-plug the LED data wire.

### Firmware integrity

- Keep TIM3 exclusive.
- Check DMA priority and latency.
- Confirm no ISR disables interrupts for too long.
- Verify reset slots for the exact strip variant.
- Confirm the CPU does not write the PWM buffer during Send.

---

## FAQ

### Do I need `HAL_Delay()` after Send for reset?

No. Reset slots are in the DMA stream and Send returns after them.

### Is Send asynchronous?

No. It blocks until the DMA frame completes. CPU setup is short but the call itself waits for the wire time.

### Can I share TIM3 with another PWM output?

No. TIM3 is dedicated to this driver. Safe restart and ARR/PSC/DMA ownership make sharing unsafe.

### Can I call Send from an interrupt?

No. Call it from one thread/main-loop context.

### Can I call SetLED while Send is waiting?

Do not. The cached frame and driver are not protected by a lock, and Send may still be encoding if called concurrently from another context.

### Does an unchanged Send really transmit?

Yes. The wire frame is always sent. Dirty skip only avoids re-encoding.

### Is brightness 0 exactly off?

Yes. The driver uses `(colour * (brightness + 1)) >> 8`. For an 8-bit input and brightness 0, even a colour value of 255 becomes `(255 * 1) >> 8 = 0`. This also provides 256 usable levels without a branch.

### Can multiple LEDs share a brightness value?

Call `SetBrightness` per LED. There is no bulk/global API.

### Why is the first LED sometimes random after reset?

The timer/GPIO can begin in an unknown state. Use safe restart and correct HAL initialization. Check for a high pulse before the first frame.

### Why is the driver object larger than a fixed two-LED driver?

Runtime counts, validation and state add code. Choose Compact/Balanced or a fixed count when those features are not needed.

### Why does Balanced disable Hue and legacy Init?

Measured size/CPU. They remain available as compile options, and the safe default keeps them enabled.

### Can I use RGBW?

No. This is a 3-byte WS2812B driver.

### Can I use 400 kHz LEDs?

No. The slot rate is 800 kHz.

### Does `Init()` call `MX_TIM3_Init()`?

No. The application must initialize the timer. Init validates and prepares the DMA/driver path.

### Does `Init()` need to be called after every Send?

No. Call it at startup and when changing count.

### Is it OK to call Init repeatedly with the same count?

Yes, but it clears the reset tail, resets brightness and forces re-encoding. It is not a free no-op.

### Can I use the driver from C++?

Yes. The header has `extern "C"` declarations.

---

## Minimal debug checklist

1. Build safe defaults, one LED.
2. Confirm `WS2812_Init(1)` does not trap.
3. Confirm GPIO is in TIM3 CH AF.
4. Confirm DMA channel is TIM3_UP, normal mode, widths correct.
5. Confirm DMA IRQ vector and handle.
6. Confirm data activity during Send.
7. Confirm Send returns.
8. Test red, green, blue separately.
9. Grow to two LEDs and verify count/data.
10. Move to Balanced/direct only after the hardware works.

---

Next: [API Reference](API.md) · [Hardware Setup](HARDWARE.md) · [Examples](EXAMPLES.md)
