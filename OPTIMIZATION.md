# WS2812B optimization report

> User-facing documentation starts at [README.md](README.md). The complete guide index is [docs/README.md](docs/README.md). This report retains the engineering measurements and verification history.

API version 3 adds optional runtime timer/channel/DMA handles through `WS2812_InitWithHandles()` while retaining the zero-overhead compile-time path. Balanced runtime-handle builds were verified on TIM1/CH1 with both HAL and direct start.

## Verdict

**Balanced beats DeepSeek on driver object text and animated CPU while retaining a variable runtime count.** It also wins when HAL instructions are included.

| Comparison | Driver text | Driver-only animated | Driver + HAL animated | Runtime count |
|---|---:|---:|---:|---|
| DeepSeek | 732 B | 269.90 | 365.09 | Fixed at compile time, 2 LEDs |
| **Balanced** | **672 B** | **263.10** | **358.77** | **1..8, including shrink/grow** |
| **Balanced + ENCODER_FRAME=2** | **684 B** | **264.10** | **359.77** | **1..8** |

Balanced full firmware is **2,440 B flash / 764 B BSS**, versus DeepSeek **3,256 / 444 B** in the same synthetic real-HAL integration. The G0 CH4/Channel7 Balanced link is **2,484 / 764 B**. Comparisons are not feature-identical: DeepSeek includes Hue/demo and fixed-two-LED storage; Balanced removes demo and several guards but adds runtime counts and MAX=8 capacity.

For the stated mostly-one-LED usage, the recommended configuration is:

```text
-DWS2812_PROFILE_BALANCED
-DWS2812_USE_DIRECT_TIM_START=1
-DWS2812_MAX_LEDS=4
```

Use `WS2812_Init(1)` normally and re-init with 2, 3 or 4 when needed. This exact profile was corpus-tested for counts 1..4:

- **704 B driver text / 378 B driver BSS**
- **180.96 driver-only / 225.63 total animated instructions for one LED**
- **2,052 B full firmware flash / 552 B BSS**
- **104 slots = 130 us** for one LED plus 80 reset slots

It avoids HAL start/stop overhead while remaining smaller than DeepSeek. The two-LED corpus reports 282.06 driver-only / 326.73 total animated instructions.

The safe default also improves: **1,394 B text / 3,924 B firmware**, down from 1,406/3,952. Driver-only animated is 353.99 versus 354.26; driver+HAL animated is 476.77 versus 477.76. Driver+HAL static is 234.22 versus 243.13.

The lean fixed-two-LED profile reaches **712 B text, 219.93 driver-only animated, 53.61 driver-only static, 315.60 total animated and 149.28 total static**. It beats DeepSeek on driver-only static and total animated; total static is effectively tied (+0.01 instruction). It intentionally uses a fixed count, `ASSUME_INITIALIZED=1` and no DSB.

## What caused the original regression

1. GCC emitted per-LED PWM destination multiplication and additional LED indexing in the encoder. Moving the outer loop and unrolling only the three color iterations improved code generation; whole-frame inlining caused spills and was rejected.
2. DMA callback pointers were rewritten every frame. They are now installed once at Init.
3. The cached DMA length was spilled across encoder calls. It is now read only at the DMA call site.
4. Timing and exclusive checks duplicated register loads at Init. They now share validation work. Send rejects foreign channels before restart writes.
5. The GPIO initializer caused a `memset` and inflated Init stack. A cold GPIO helper reduced the main Init frame.
6. Low-overhead profiles now reuse the CubeMX MSP GPIO and DMA configuration instead of repeating `HAL_GPIO_Init` and `HAL_DMA_Init`. DMA instance linkage and callbacks are still installed. `WS2812_INIT_DMA_CONFIG=1` restores full DMA setup.
7. The packed 16-entry nibble LUT costs 112 B more than the pair LUT and saves 22 animated instructions. The pair LUT remains the size winner.
8. Direct start reduces real HAL overhead and full-firmware flash, but is charged more driver-only instructions because HAL bodies are excluded from that metric. Both metrics are reported below.
9. MAX capacity dominates RAM. MAX=8 uses 590 B in the low-overhead profile; MAX=4 uses 378 B. Byte DMA saves RAM but costs encoder instructions.
10. Reset clearing remains Init-only. The DMA reset tail, GRB order, brightness scaling, leading slots and unchanged-frame behavior are unchanged.

## Exact measurements

GCC 14.3.1, Cortex-M0+, `-Os`, identical flags and corpus. “Driver” includes `WS2812_*` and `HueToRGB`; “Total” includes HAL and driver instructions but excludes the benchmark loop. Firmware flash is linked `.text + .data`.

| Profile | Driver text B | Driver BSS B | FW flash B | FW BSS B | Init/Send frame B | Driver anim | Total anim | Driver static | Total static |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Original | 780 | 268 | 3,312 | 440 | 40/40 | 1,606.56 | 1,717.86 | 1,578.12 | 1,689.42 |
| DeepSeek | 732 | 269 | 3,256 | 444 | 40/16 | 269.90 | 365.09 | 54.08 | 149.27 |
| GLM | 936 | 268 | 3,024 | 436 | 40/40 | 342.98 | 394.30 | 319.22 | 370.54 |
| GPT | 756 | 60 | 3,272 | 232 | 40/40 | 477.82 | 588.07 | 454.06 | 564.31 |
| Previous safe | 1,406 | 1,017 | 3,952 | 1,192 | 56/40 | 354.26 | 477.76 | 119.63 | 243.13 |
| Previous compact | 1,178 | 591 | 3,172 | 768 | 48/24 | 314.38 | 359.80 | 91.63 | 137.05 |
| Previous compact byte | 1,150 | 319 | 3,144 | 496 | 48/24 | 482.34 | 527.74 | 95.25 | 140.65 |
| **New safe** | **1,394** | 1,017 | **3,924** | 1,192 | 40/32 | **353.99** | **476.77** | **111.44** | **234.22** |
| New compact | 1,078 | 591 | 2,824 | 768 | 24/32 | 322.05 | 366.73 | 88.41 | 133.09 |
| New compact byte | 1,086 | 319 | 2,832 | 496 | 24/32 | 372.05 | 416.69 | 90.89 | 135.53 |
| New smallest | 636 | 590 | 1,984 | 764 | 16/24 | 312.10 | 356.77 | 79.45 | 124.12 |
| New smallest byte | 640 | 318 | 1,988 | 492 | 16/24 | 362.08 | 406.71 | 81.91 | 126.54 |
| **New Balanced** | **672** | 590 | **2,440** | 764 | 16/24 | **263.10** | **358.77** | 60.15 | 155.82 |
| Balanced FRAME=2 | 684 | 590 | 2,452 | 764 | 16/16 | 264.10 | 359.77 | 59.17 | 154.84 |
| Balanced + nibble LUT | 764 | 590 | 2,532 | 764 | 16/24 | 241.10 | 336.77 | 59.93 | 155.60 |
| **Balanced direct MAX=4** | **704** | **378** | **2,052** | **552** | 16/24 | 282.06 | **326.73** | 79.11 | **123.78** |
| Balanced direct MAX=4, **1 LED** | 704 | 378 | 2,052 | 552 | 16/24 | **180.96** | **225.63** | 78.00 | **122.67** |
| Balanced direct MAX=2 | 700 | 272 | 2,048 | 444 | 16/24 | 282.04 | 326.71 | 79.09 | 123.76 |
| New Fastest direct | 804 | 590 | 2,152 | 764 | 16/24 | 260.10 | 304.77 | 78.93 | 123.60 |
| Fastest direct, fixed 2 | 764 | 270 | 2,112 | 444 | 8/24 | 244.73 | 289.40 | 78.41 | 123.08 |
| Fastest HAL | 764 | 590 | 2,532 | 764 | 16/24 | 241.10 | 336.77 | 59.93 | 155.60 |
| Fastest HAL, fixed 2 | 724 | 270 | 2,492 | 444 | 8/24 | 225.73 | 321.40 | 59.41 | 155.08 |
| Lean HAL, fixed 2 | 712 | 270 | 2,480 | 444 | 8/24 | 219.93 | 315.60 | 53.61 | 149.28 |
| Compact + HAL start | 1,038 | 591 | 3,204 | 768 | 24/32 | 303.05 | 398.73 | 69.41 | 165.09 |

Baseline driver objects were preserved, not rebuilt from modified source. Their published object sizes are reproduced exactly: 780/732/936/756 B and 1,406/1,178/1,150 B. `bench\relink_baseline.py` relinks only those preserved objects with the final harness for the total-CPU comparison. Baseline full-firmware sizes come from the preserved baseline firmware ELFs. They are not silently substituted with new-driver builds.

The earlier quoted full-firmware totals used another integration: Original 3,700 B, DeepSeek 3,520 B, GLM 3,412 B, GPT 3,660 B, previous safe 4,172 B, compact 3,384 B and compact byte 3,356 B. The previous fastest point was 3,592 B / 296.2 driver animated / 73.5 static. Those values are not mixed into the common-harness table.

### Stack interpretation

The table reports individual `-fstack-usage` frames, **not worst-case call-chain or interrupt stack**. Examples:

- Safe Send chain: Send 32 + EncodeFrame 24 + EncodeLED 20 = **76 B lower bound**.
- Safe Init plus GPIO helper: 40 + 32 = **72 B lower bound**.
- Balanced direct MAX=4: Send 24 + EncodeLED 20 = **44 B lower bound**.
- Balanced FRAME=2: Send 16 + EncodeFrame 24 + EncodeLED 20 = **60 B lower bound**.
- Lean fixed Send chain: 24 + 20 = **44 B lower bound**.

HAL callees, DMA interrupt frames and benchmark code are excluded. No stack-overflow test or silicon worst-case measurement is claimed.

### Frame timing

Two LEDs plus 80 reset slots use 128 slots = **160.00 us**. One LED uses 104 slots = **130.00 us**. Two LEDs with 44 reset slots use 92 slots = **115.00 us**. These are `slots * 1.25 us + HAL_Delay` calculations, not scope measurements and not claims that instruction-count differences change frame rate.

## Profile choices

| Profile | Intended use | Main tradeoffs |
|---|---|---|
| Safe default | Maximum validation/recovery | Runtime MAX=16, timing/exclusive validation, safe restart, guards, HAL start, GPIO/DMA setup, Hue/legacy, DSB, WFE and pre-Init no-op |
| `WS2812_PROFILE_COMPACT` | Lower overhead with timing/exclusive checks | MAX=8, direct start; several guards off; GPIO retained; MSP DMA setup required |
| `WS2812_PROFILE_BALANCED` | Best object-size/animated/runtime-count balance | MAX=8, HAL start, unrolled pair LUT, MSP DMA/GPIO reuse; validation/demo/legacy off; pre-Init guard, DSB, dirty skip and WFE retained |
| Balanced + direct + MAX=4 | **Recommended mostly-one-LED configuration** | Runtime 1..4, direct start, 378 B driver BSS |
| `WS2812_PROFILE_FASTEST` | Lowest direct encoder CPU | Packed nibble LUT; larger object text |
| `WS2812_PROFILE_SMALLEST` | Minimum object/full flash | Pair LUT without color unrolling; slower animation |
| Any + `WS2812_USE_BYTE_DMA=1` | Minimum PWM RAM | MSIZE=BYTE, PSIZE=HALFWORD; slower encoding |
| Any + `WS2812_FIXED_LED_COUNT=n` | Specialized frame length | Init(n) remains public but rejects every other count; InitDefault follows n |

`WS2812_INIT_DMA_CONFIG=0` in low-overhead profiles requires MSP to provide the selected TIM3 update DMA setup with PSIZE=HALFWORD and the chosen byte/halfword MSIZE. `WS2812_START_FAILURE_CLEANUP=0` in those profiles means a returning PWM-start error handler requires application recovery; safe default cleanup remains enabled. The `ASSUME_INITIALIZED` runtime-count/frame-encoder combination is rejected at compile time to prevent count underflow.

`-flto` reduced the Fastest direct full link to **1,544 B flash / 768 B BSS**, versus 2,152/764 without LTO. LTO objects contain IR, so no standalone object-text or stack comparison is claimed. LTO changes whole-project build assumptions and is not required for the wins above.

## Verification

Both GCC versions passed the expanded matrix with `-Wall -Wextra -Werror`:

| Check | GCC 14.3.1 | GCC 13.3.1 |
|---|---:|---:|
| Total matrix entries | 46/46 | 46/46 |
| Valid builds with 1,006 complete streams | 34 | 34 |
| Complete golden-model streams | 34,204 | 34,204 |
| Hue values checked | 5,632 | 5,632 |
| Compile-negative configurations rejected | 6 | 6 |
| C++ translation units passed | 4 | 4 |
| Failures | 0 | 0 |

Total across both compilers: **68,408 complete DMA streams** and **11,264 hue checks**.

Coverage includes C0 8 MHz/ARR=9/CH3/3-6, C0 48 MHz/ARR=59/CH3/18-36, G0 64 MHz/ARR=79/CH4/24-48 with both DMA mappings, additional C0 CH1 validation, C0 runtime handles on TIM1 with HAL and direct start, Hue on/off, byte/halfword DMA including default-safe byte encoding, HAL/direct start, leading 0/2, reset 44/80, counts 1/2/3/MAX, fixed 0/2/3, fixed-count legacy InitDefault, dirty-skip on/off, safe/compact/Fastest/Smallest/Balanced, the MAX=4 mostly-one-LED profile, legacy off and C++.

Every slot is compared with an independent GRB/brightness model. Tests include brightness 0/1/127/254/255, black/white/random frames, count shrink/grow, reset poisoning, unchanged-frame retransmission without re-encoding, changed frames, out-of-range setters, invalid counts before and after valid Init, returning `Error_Handler`, direct CCER-dependent CEN behavior, and PWM-start retry when cleanup is enabled. Timing faults cover ARR/PSC/channel/preload/fast/PWM mode/OCxREF clear/polarity/slave/external clock/OPM/UDIS/direction/CMS/duty and exclusive activity. OCCS is checked on C0 and G0.

The timeout value is dynamically checked against `ceil(slots/800)+margin`; the arithmetic was also exhaustively verified for all slot counts 0..65,535. Unicorn raises `UC_ERR_INSN_INVALID` for WFE, so WFE presence and WFI absence are verified statically. The timeout execution test uses `WS2812_WAIT_EVENT=0`; low-power WFE sleep behavior is not claimed as dynamically or silicon verified.

Exact commands, toolchain paths, flags and modeling details are in `bench\README.md`. Raw results are in `bench\out\summary.json`, `matrix_gcc14.json`, `matrix_gcc13.json` and `matrix_summary.json`.

## Remaining caveats

- No physical STM32C031/G071, LED strip, oscilloscope or logic analyzer was used. Electrical timing and byte-to-halfword DMA zero-extension still need target validation.
- The driver is blocking and non-thread-safe. Low-overhead profiles require preconfigured MSP GPIO/DMA, DMA clock and IRQ.
- Timing validation is an Init-time register/bounds validator, not a GPIO alternate-function or analog duty-cycle proof. Send checks foreign channels before restart but does not revalidate every timing register per frame.
- Default timeout is off. When enabled it requires a running HAL tick/SysTick and interrupt/wakeup routing; a stopped tick cannot time out.
- Full-firmware and CPU comparisons are emulator/synthetic-integration measurements, not hardware-validated frame-rate claims.
