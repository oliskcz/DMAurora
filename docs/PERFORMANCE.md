# Performance guide

This page helps choose a profile and explains what the published measurements do—and do not—mean.

**Contents**

- [The two timings](#the-two-timings)
- [TL;DR profile choices](#tldr-profile-choices)
- [Size and CPU table](#size-and-cpu-table)
- [Mostly-one-LED recommendation](#mostly-one-led-recommendation)
- [RAM and capacity](#ram-and-capacity)
- [Stack interpretation](#stack-interpretation)
- [LTO](#lto)
- [What was measured](#what-was-measured)
- [What was not measured](#what-was-not-measured)
- [Reproduce the numbers](#reproduce-the-numbers)

---

## The two timings

LED work has two separate costs:

1. **Wire time** — fixed by the WS2812B protocol:
   ```text
   slots × 1.25 us
   ```
2. **CPU time** — encoding cached colours, configuring DMA and waiting.

The second is much smaller than the first. Optimizing instruction count does not make the LED frame faster than 1.25 µs per slot. It reduces CPU availability cost and energy while the DMA frame runs.

An unchanged `Send()` still transmits a full frame. Dirty-skip removes only the encode work.

---

## TL;DR profile choices

| Goal | Start with |
|---|---|
| Mostly one LED, may grow to 2–4 | **Balanced + direct + `MAX_LEDS=4`** |
| Runtime 1..8, smallest driver text | Balanced |
| Maximum safety and feature retention | Safe default |
| Timing validation at lower overhead | Compact |
| Lowest direct encoder CPU | Fastest or fixed-count Fastest |
| Lowest full firmware flash | Smallest or Balanced |
| Lowest PWM RAM | `WS2812_USE_BYTE_DMA=1` |

Do not select a profile based only on the smallest number. It may disable validation, GPIO/DMA configuration, Hue/demo or legacy compatibility.

---

## Size and CPU table

GCC 14.3.1, Cortex-M0+, `-Os`. “Driver” counts `WS2812_*` and `HueToRGB`; “total” includes HAL but excludes the benchmark loop. All rows use identical harness code for comparison.

| Configuration | Driver text | Driver BSS | Driver anim | Total anim | Driver static | Total static |
|---|---:|---:|---:|---:|---:|---:|
| Original reference | 780 | 268 | 1,606.56 | 1,717.86 | 1,578.12 | 1,689.42 |
| DeepSeek reference | 732 | 269 | 269.90 | 365.09 | 54.08 | 149.27 |
| GLM reference | 936 | 268 | 342.98 | 394.30 | 319.22 | 370.54 |
| GPT reference | 756 | 60 | 477.82 | 588.07 | 454.06 | 564.31 |
| Safe default | 1,394 | 1,017 | 353.99 | 476.77 | 111.44 | 234.22 |
| Compact | 1,078 | 591 | 322.05 | 366.73 | 88.41 | 133.09 |
| **Balanced** | **672** | 590 | **263.10** | **358.77** | 60.15 | 155.82 |
| Balanced FRAME=2 | 684 | 590 | 264.10 | 359.77 | 59.17 | 154.84 |
| Balanced + nibble LUT | 764 | 590 | 241.10 | 336.77 | 59.93 | 155.60 |
| Balanced direct MAX=4 | 704 | 378 | 282.06 | 326.73 | 79.11 | 123.78 |
| **Balanced direct MAX=4, 1 LED** | 704 | 378 | **180.96** | **225.63** | 78.00 | 122.67 |
| Fastest direct | 804 | 590 | 260.10 | 304.77 | 78.93 | 123.60 |
| Fastest direct fixed 2 | 764 | 270 | 244.73 | 289.40 | 78.41 | 123.08 |
| Fastest HAL fixed 2 | 724 | 270 | 225.73 | 321.40 | 59.41 | 155.08 |
| Lean HAL fixed 2 | 712 | 270 | 219.93 | 315.60 | 53.61 | 149.28 |
| Smallest | 636 | 590 | 312.10 | 356.77 | 79.45 | 124.12 |
| Runtime Balanced MAX=4, 1 LED | 860 | 390 | 170.36 | 266.03 | 67.40 | 163.07 |

“Anim” and “static” are dynamic instruction counts per frame for the two-LED corpus, including one-time Init amortized over 100 frames. “Static” means an unchanged frame, not a compile-time constant.

### Firmware flash

| Configuration | Linked flash | Linked BSS |
|---|---:|---:|
| Safe default | 3,924 B | 1,192 B |
| Compact | 2,824 B | 768 B |
| **Balanced** | **2,440 B** | 764 B |
| Balanced direct MAX=4 | 2,052 B | 552 B |
| Fastest direct | 2,152 B | 764 B |
| Smallest | 1,984 B | 764 B |
| DeepSeek reference | 3,256 B | 444 B |

These firmware values come from the common synthetic real-HAL integration. They are not directly comparable to a different project’s startup, linker or application code.

Full profile table and measurement history: [OPTIMIZATION.md](../OPTIMIZATION.md).

---

## Mostly-one-LED recommendation

Build:

```text
WS2812_PROFILE_BALANCED
WS2812_USE_DIRECT_TIM_START=1
WS2812_MAX_LEDS=4
```

Measured for one active LED:

| Metric | Value |
|---|---:|
| Driver text | 704 B |
| Driver BSS | 378 B |
| Full flash / BSS | 2,052 / 552 B |
| Driver animated | 180.96 instructions/frame |
| Driver+HAL animated | 225.63 instructions/frame |
| Encoding frame | 104 slots |
| Wire time | 130 µs |

Runtime counts 1–4 were verified with 1,006 complete streams each across the matrix. The capacity can grow without recompiling.

If you need only one LED forever, `WS2812_MAX_LEDS=1` reduces RAM further. If you need 1–8, omit the MAX override and use Balanced’s default capacity 8.

### Runtime-handle alternative

If the timer/channel/DMA must be selected by the application, enable `WS2812_ENABLE_RUNTIME_HANDLES=1` and use `WS2812_InitWithHandles()`. In the same Balanced MAX=4 configuration:

| Metric | Value |
|---|---:|
| Driver text | 860 B |
| Driver BSS | 390 B |
| One-LED driver animated | 170.36 |
| One-LED driver+HAL animated | 266.03 |
| One-LED frame | 130 µs |

The dynamic path adds pointer and channel-dispatch code, but remains practical for the mostly-one-LED use case. Use the compile-time path when the timer is fixed and minimum flash is the priority.

---

## RAM and capacity

The static buffers scale linearly with capacity. Halfword PWM storage uses two slots per 32-bit word:

Approximate driver BSS:

| Capacity | Halfword | Byte DMA |
|---:|---:|---:|
| 1 | ~219 B | ~115 B |
| 2 | ~272 B | ~168 B |
| 4 | ~378 B | ~274 B |
| 8 | ~590 B | ~318 B |
| 16 | ~1,017 B | ~550 B |

Exact values vary by alignment and enabled state fields. Byte DMA is not scope-verified for zero-extension on the target DMA.

### Why capacity matters more than encoder micro-optimization

At MAX=16, the PWM buffer alone is nearly 1 KB. Reducing capacity from 16 to 4 saves roughly 550 B—far more than most code-layout changes. Choose the smallest capacity that meets the product requirement.

---

## Stack interpretation

The stack values in tables are individual function frames from `-fstack-usage`, not peak call-chain depth.

| Path | Individual frames | Lower-bound chain |
|---|---|---:|
| Safe Send | 32 + 24 + 20 | 76 B |
| Safe Init + GPIO helper | 40 + 32 | 72 B |
| Balanced direct MAX=4 Send | 24 + 20 | 44 B |
| Balanced FRAME=2 Send | 16 + 24 + 20 | 60 B |
| Lean fixed Send | 24 + 20 | 44 B |

Notes:

- HAL callees are not included in these lower bounds.
- DMA interrupt stack is not included.
- No overflow test was performed.
- Always leave additional stack for HAL, interrupts and application callers.

---

## LTO

`-flto` reduced the Fastest direct full link to approximately **1,544 B flash / 768 B BSS** in the measured integration.

Caveats:

- LTO objects contain intermediate representation, not a comparable final object size.
- LTO changes whole-project build assumptions.
- Dynamic function boundaries may disappear, so the driver-only instruction metric no longer maps cleanly.
- The reported wins do not require LTO.

Use LTO only if the whole project is built and tested with it consistently.

---

## What was measured

- `arm-none-eabi-size` for object and linked firmware.
- `-fstack-usage` for individual frames.
- Unicorn execution of actual compiled Thumb instructions.
- Animated corpus: 100 frames with two LEDs changed each frame.
- Static corpus: 100 unchanged frames.
- One frame including Init.
- 256 HueToRGB calls when enabled.
- 1,000 calls to each setter.
- GCC 14.3.1 and GCC 13.3.1.
- C0 8/48 MHz, G0 64 MHz, real HAL sources.

The measurement environment and commands are in [bench/README.md](../bench/README.md).

### Frame-time assumptions

| LEDs | Leading | Reset | Slots | Wire time |
|---:|---:|---:|---:|---:|
| 1 | 0 | 80 | 104 | 130 µs |
| 2 | 0 | 80 | 128 | 160 µs |
| 4 | 0 | 80 | 176 | 220 µs |
| 2 | 0 | 44 | 92 | 115 µs |

No `HAL_Delay` is included. The visible animation rate can be slower because of application delays.

---

## What was not measured

- Oscilloscope or logic-analyzer waveform quality
- Physical LED strip behavior
- Power consumption
- Stack high-water mark
- Worst-case interrupt latency
- DMA bus contention
- Silicon zero-extension for byte-to-halfword DMA
- Electrical margin at temperature/voltage extremes

CPU instruction counts are not a hardware frame-rate benchmark. Wire time is fixed by slot count.

---

## Reproduce the numbers

From the library root:

```powershell
python bench\build.py --suite new --gcc 14
python bench\measure.py bench\out\build_new_gcc14.json
python bench\matrix.py --gcc 14 --frames 1006
python bench\matrix.py --gcc 13 --frames 1006
python bench\summarize.py
```

See [Benchmark harness](../bench/README.md) for toolchain paths, flags, baseline provenance and emulator details.

---

Next: [Examples](EXAMPLES.md) · [Configuration](CONFIGURATION.md) · [Optimization report](../OPTIMIZATION.md)
