# Performance

Measurements below use GCC 14.3.1, Cortex-M0+, `-Os`, with function/data sections and real STM32C0 HAL sources.

"Instructions" is a dynamic count from the emulator, not a hardware timing measurement. Animated frames change two LEDs; static frames send an unchanged frame. One-time Init is amortized over 100 frames.

## Driver size and instructions

| Configuration | Text | BSS | Animated | Static |
|---|---:|---:|---:|---:|
| Reference fixed 2-LED driver | 732 B | 269 B | 269.90 | 54.08 |
| Safe default, MAX=16 | 1,394 B | 1,017 B | 353.99 | 111.44 |
| Compact, MAX=8 | 1,078 B | 591 B | 322.05 | 88.41 |
| Balanced, MAX=8 | 672 B | 590 B | 263.10 | 60.15 |
| Balanced direct, MAX=4 | 704 B | 378 B | 282.06 | 79.11 |
| Fastest direct, MAX=8 | 804 B | 590 B | 260.10 | 78.93 |
| Smallest, MAX=8 | 636 B | 590 B | 312.10 | 79.45 |

Single-LED Balanced direct with MAX=4:

| Metric | Value |
|---|---:|
| Driver text | 704 B |
| Driver BSS | 378 B |
| Animated instructions | 180.96 |
| Static instructions | 78.00 |
| Wire time | 130 µs |

Runtime-handle support adds pointer and dynamic-channel code. The same Balanced MAX=4 profile using runtime handles measures 860 B text and 390 B BSS.

## RAM

Approximate driver RAM includes the PWM buffer, cached colours, brightness and state.

| Capacity | Halfword | Byte DMA |
|---:|---:|---:|
| 1 | 219 B | 115 B |
| 2 | 272 B | 168 B |
| 4 | 378 B | 274 B |
| 8 | 590 B | 318 B |
| 16 | 1,017 B | 550 B |

The PWM buffer is usually the largest part. Set `WS2812_MAX_LEDS` to the actual maximum chain length.

Byte DMA saves RAM but increases encoder instructions. It has not been verified on physical hardware.

## Stack

Reported values are individual function frames from `-fstack-usage`, not worst-case call-chain usage.

| Configuration | Init | Send |
|---|---:|---:|
| Safe default | 40 B | 32 B |
| Balanced | 16 B | 24 B |
| Balanced runtime handles | 8 B | 24 B |
| Smallest | 16 B | 24 B |

Safe Send calls an encoder helper, so the call chain is larger than the Send frame alone. Add margin for HAL, interrupts and application callers.

## Frame time

Wire time is fixed by the LED protocol:

```text
slots = leading + 24 * LEDs + reset
time  = slots * 1.25 us
```

With 80 reset slots:

| LEDs | Slots | Time |
|---:|---:|---:|
| 1 | 104 | 130 µs |
| 2 | 128 | 160 µs |
| 4 | 176 | 220 µs |
| 8 | 272 | 340 µs |

CPU encoder work is much shorter than the DMA frame. Profile instruction differences do not change the WS2812B wire rate.

## LTO

With whole-project LTO, the Fastest direct link measured approximately 1,544 B flash and 768 B BSS. LTO changes object boundaries and build assumptions, so it is reported only as a complete-firmware result.

## Reproducing

The harness is under [`../bench/`](../bench/README.md).

```powershell
python bench\build.py --suite new --gcc 14
python bench\measure.py bench\out\build_new_gcc14.json
python bench\matrix.py --gcc 14 --frames 1006
python bench\matrix.py --gcc 13 --frames 1006
python bench\summarize.py
```

The full engineering report is in [OPTIMIZATION.md](../OPTIMIZATION.md).

## Verification status

Final matrix: 46 entries on each compiler, including 34 builds with 1,006 DMA streams each. It covers GCC 13.3.1 and 14.3.1, C0 and G0 HAL projects, halfword and byte DMA, direct and HAL start, leading/reset variations, runtime handles, invalid configurations and C++ compilation.

No physical board, LED strip, logic analyzer or oscilloscope was used. Electrical timing and mixed-width DMA behavior still require target validation.
