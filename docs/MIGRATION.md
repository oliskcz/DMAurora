# Migration guide

This page covers migration from the older Lyrion WS2812B driver variants and from the earlier zero-argument Init API.

**Contents**

- [What changed](#what-changed)
- [Fast migration path](#fast-migration-path)
- [Old zero-argument Init](#old-zero-argument-init)
- [Capacity and count](#capacity-and-count)
- [Leading slots](#leading-slots)
- [Timer values](#timer-values)
- [Reset and delay](#reset-and-delay)
- [Function mapping](#function-mapping)
- [Profile migration](#profile-migration)
- [Adopting runtime handles](#adopting-runtime-handles)
- [Compile definitions](#compile-definitions)
- [Behaviour differences](#behaviour-differences)
- [Verification after migration](#verification-after-migration)

---

## What changed

| Area | Older driver | Optimized driver |
|---|---|---|
| Active count | Compile-time usually | Runtime `Init(count)` |
| Capacity | Often fixed macro | `MAX_LEDS`, independent of active count |
| Reset | Sometimes blocking delay | Reset-low slots in DMA stream |
| Colour order | API RGB, wire GRB | Same |
| Timer validation | Limited/optional | Optional comprehensive Init check |
| Profiles | Minimal | Safe, Compact, Balanced, Fastest, Smallest |
| Legacy helper | Zero-argument Init | `InitDefault()` + `WS2812_LED_COUNT` |
| DMA callback setup | Every Send in older variants | Once at Init |
| Wait | WFI/blocking variants | WFE with optional timeout |
| C++ | Sometimes C only | `extern "C"` supported |

The public SetLED/SetBrightness semantics and RGB input order remain familiar. The main operational changes are runtime Init, capacity/count separation, and DMA reset ownership.

---

## Fast migration path

If old application code is otherwise correct:

```c
/* Old */
WS2812_Init();

/* New, option A: keep legacy count */
WS2812_InitDefault();
```

Set:

```text
WS2812_LED_COUNT=<old count>
WS2812_ENABLE_LEGACY_INIT=1
```

Then verify timer/DMA definitions and rebuild.

For new code, prefer:

```c
WS2812_Init(actual_count);
```

and capacity:

```text
WS2812_MAX_LEDS=<maximum count>
```

---

## Old zero-argument Init

### Option A: compatibility wrapper

`WS2812_InitDefault()` uses the deprecated `WS2812_LED_COUNT` alias.

```c
WS2812_LED_COUNT=2
WS2812_ENABLE_LEGACY_INIT=1
```

```c
WS2812_InitDefault();
```

This preserves old source without changing every call site.

### Option B: update call sites

```c
WS2812_Init(2);
```

Set capacity separately:

```text
WS2812_MAX_LEDS=8
```

### C has no overloading

The old and new functions cannot share the name `WS2812_Init`. A source that still calls `WS2812_Init()` with no arguments receives a compiler error. Update it or use `InitDefault()`.

Balanced, Fastest and Smallest set `WS2812_ENABLE_LEGACY_INIT=0`; add the macro if the compatibility helper must remain.

---

## Capacity and count

Old code that used one macro for both storage and transmit length now has two concepts:

```text
MAX_LEDS        = static capacity, for example 4
Init(1)         = one LED active now
```

Migration examples:

| Old intent | New configuration |
|---|---|
| Exactly 2 LEDs, never changes | `MAX_LEDS=2`, `Init(2)` |
| Usually 1, sometimes 4 | `MAX_LEDS=4`, `Init(1)` / `Init(4)` |
| Compile-time fixed 2 | optional `FIXED_LED_COUNT=2` |
| Old `LED_COUNT=2` | `MAX_LEDS=2`, `Init(2)` or legacy helper |

Do not set `FIXED_LED_COUNT` for a runtime 1-to-N product.

---

## Leading slots

Some older C0 code used one leading slot in halfword mode. The optimized halfword encoder stores two PWM slots per 32-bit word, so an odd leading count cannot be represented naturally.

New default:

```text
WS2812_LEADING_SLOTS=0
```

Allowed halfword values are even, such as 0, 2, 4. A compilation error rejects odd leading slots in halfword mode. Use byte DMA if an engineering requirement truly needs odd leading slots, but verify target DMA behavior.

Most projects should leave leading at 0.

---

## Timer values

Older code may hard-code values from a different clock. Replace them with the actual target values:

| Target | Compare 0 | Compare 1 |
|---|---:|---:|
| C0 8 MHz, ARR=9 | 3 | 6 |
| 48 MHz, ARR=59 | 18 | 36 |
| G0 64 MHz, ARR=79 | 24 | 48 |

Also verify:

- CH3 on the C0 project
- CH4 on the G0 project
- `hdma_tim3_up` on G0
- G0 IRQ mapping, including the shared CH4–7 vector for Channel7
- compare preload enabled
- PWM mode 1, active high

The safe validator reports mismatches at Init. Low-overhead profiles trust the project configuration.

---

## Reset and delay

### Remove trailing reset delays added for the old driver

If the old code did:

```c
WS2812_Send();
HAL_Delay(1);
```

do not keep that solely for LED reset. The optimized driver includes reset-low DMA slots.

```c
WS2812_Send();     /* reset is already in the stream */
```

Keep application delays only for animation timing.

### Reset slots versus old fixed delay

Use:

```text
WS2812_RESET_SLOTS=80
```

for classic WS2812B. Increase for strips requiring longer low time. Reset slots are not a delay after Send; they are part of the wire frame.

### DMA tail

Do not truncate or stop the DMA tail in application code. The driver controls the transfer length.

---

## Function mapping

| Old call | New call |
|---|---|
| `WS2812_Init()` | `WS2812_Init(count)` or `WS2812_InitDefault()` |
| `WS2812_SetLED(...)` | unchanged |
| `WS2812_SetBrightness(...)` | unchanged |
| `WS2812_Send()` | unchanged |
| `HueToRGB(...)` | unchanged if enabled |
| `WS2812_Example1()` | unchanged if enabled |
| Old `WS2812_LED_COUNT` | capacity alias or legacy Init count |
| DMA callbacks installed in Send | installed at Init |
| WFI variants | WFE, with `WS2812_WAIT_WFI` alias |

Any old helper named differently must be mapped by the application.

---

## Profile migration

### From a full-featured or original driver

Start with the safe default. It enables:

- timing validation
- exclusive checks
- safe restart
- busy/error guards
- GPIO/DMA clock/IRQ setup
- Hue/demo and legacy Init

Build and prove hardware, then reduce features.

### From a small direct-driver variant

Balanced or Smallest is usually closest:

- direct or HAL start matching old behavior
- MSP-owned GPIO/DMA
- no validation
- no demo

Read [Profiles](CONFIGURATION.md#profile-comparison) before switching.

### From DeepSeek-style fixed 2 LEDs

Options:

| Need | Configuration |
|---|---|
| Exact fixed behavior | `FIXED_LED_COUNT=2`, likely Fastest |
| Fixed count but runtime API | `MAX_LEDS=2`, `Init(2)` |
| Runtime 1..N | Balanced + direct + `MAX_LEDS=N` |

A fixed build saves specialization bytes but rejects changing count. Use it only when the product truly has a fixed chain.

---

## Adopting runtime handles

Previous integration selected the timer/channel/DMA entirely with compile definitions. That remains supported.

If the application already owns concrete handles and you want to pass them at runtime:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, count);
```

Changes:

- `WS2812_TIM_HANDLE`, `WS2812_TIM_CHANNEL`, `WS2812_DMA_HANDLE`, DMA instance and IRQ macros are not used by `InitWithHandles`.
- The application must configure the timer, GPIO AF, DMA channel, DMA clock and IRQ.
- `InitWithHandles` does not call `HAL_DMA_Init`, `HAL_GPIO_Init` or enable NVIC.
- The selected timer is validated when validation is enabled.
- Later count changes can call `WS2812_Init(count)` and retain the selected handles.
- In runtime-handle mode, call `InitWithHandles` before `WS2812_Init(count)`/`InitDefault`.
- API version is now 3.

The runtime path adds pointer/dynamic-channel overhead. Keep the compile-time path for the smallest/fastest build.

---

## Compile definitions

A migration checklist:

- [ ] Remove old profile macros not understood by this header
- [ ] Set `WS2812_MAX_LEDS` or legacy `WS2812_LED_COUNT`
- [ ] Set C0/G0 compare values
- [ ] Set G0 TIM channel and DMA handle/instance/IRQ
- [ ] Decide HAL or direct start
- [ ] Decide validation on/off
- [ ] Decide GPIO/DMA ownership
- [ ] Decide Hue/legacy retention
- [ ] Confirm byte/halfword DMA matches MSP
- [ ] Confirm reset/leading slot values
- [ ] Update DMA IRQ handler to the selected handle
- [ ] Confirm no old callback code expects Send to reinstall callbacks

Use [Configuration](CONFIGURATION.md) for defaults.

---

## Behaviour differences

### Init resets brightness

Old cached brightness values do not survive Init. Set brightness again if needed.

### Init preserves RGB

Old cached colours remain after a count change. Newly grown LEDs may still be black until set.

### Init clears the active reset tail

This prevents stale colour data from being transmitted as reset slots after a count change.

### Send before Init is a no-op

By default, no frame is sent until Init succeeds. The expert `ASSUME_INITIALIZED` option removes this guard and is not recommended.

### Invalid count calls Error_Handler

The driver does not silently clamp counts.

### TIM3 is exclusive

An old design sharing TIM3 must be changed. Sharing is not supported.

### DMA callbacks are installed once

If application code overwrote the completion callback every frame under the old driver, remove that work. Init owns the callbacks.

### Low-overhead profiles do not self-configure

If old code relied on the driver to enable clocks, configure GPIO/DMA or enable the IRQ, use the safe default or configure those in MSP.

### No WFI

The wait instruction is WFE. The `WS2812_WAIT_WFI` macro name is retained only for compatibility.

### No blocking reset tail

Reset is part of DMA. A `HAL_Delay(1)` added after Send is redundant for LED reset.

---

## Verification after migration

1. Compile with `-Wall -Wextra -Werror`.
2. Run the safe build with one LED.
3. Test red, green and blue.
4. Test the real active count.
5. Change count at runtime if the product allows it.
6. Confirm DMA IRQ handling.
7. Scope data if available.
8. Switch to the intended profile.
9. Re-test one LED and the maximum chain.
10. Measure RAM/flash and confirm capacity.

Expected failure signs:

- Init traps -> timer/count/DMA/exclusive configuration mismatch.
- First pixel corrupt -> preload, GPIO, compare values.
- Later pixels wrong -> count/length/reset.
- Send hangs -> IRQ handle/vector/enable.
- Random flicker -> electrical or shared-resource issue.

See [Troubleshooting](TROUBLESHOOTING.md).

---

Next: [Configuration](CONFIGURATION.md) · [API Reference](API.md) · [Getting Started](GETTING_STARTED.md)
