# WS2812B benchmark and verification harness

This directory is self-contained under `Optimized\WS2812B`; the reference drivers and HAL projects are read-only.

## Toolchain and flags

- GCC 14.3.1: `C:\ST\STM32CubeIDE_1.18.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.14.3.rel1.win32_1.0.100.202602081740\tools\bin`
- GCC 13.3.1: `...\com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.13.3.rel1.win32_1.0.0.202411081344\tools\bin`
- C0 HAL: `C:\Users\Oliver Zoller\Documents\Lyrion\Lyrion-Core\Lyrion-Core-C0`
- G0 HAL: `C:\Users\Oliver Zoller\Documents\Lyrion\Lyrion-Core\Lyrion-Core-G0`
- Python 3.11 with `unicorn` and `pyelftools`.

All drivers and harness objects use:

```text
-Os -mcpu=cortex-m0plus -mthumb -std=c99
-ffunction-sections -fdata-sections -fno-common
-ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns
-fno-jump-tables -Wall -Wextra -Werror -fstack-usage
```

Firmware links use `--gc-sections`, nano/nosys specs, the real C0 startup/system files and these real HAL sources: `hal`, `hal_cortex`, `hal_dma`, `hal_gpio`, `hal_tim`, `hal_tim_ex`. `bench/src/fw_main.c` and `fw_link.ld` are the common synthetic integration. LTO is measured separately because it changes project build assumptions.

## Commands

Run from `Optimized\WS2812B`:

```powershell
# Reference and pre-optimization artifacts
python bench\build.py --suite before --gcc 14
python bench\measure.py bench\out\build_before_gcc14.json

# Final profiles and dynamic instruction corpus
python bench\build.py --suite new --gcc 14
python bench\measure.py bench\out\build_new_gcc14.json --only new_safe --only new_balanced --only new_fastest_hal

# Full runtime matrix on both compilers (1006 streams per valid build)
python bench\matrix.py --gcc 14 --frames 1006
python bench\matrix.py --gcc 13 --frames 1006

# Aggregate measurements and matrix totals
python bench\summarize.py

# Compile every public example with GCC 14 and GCC 13
python bench\build_examples.py

# Compile the README quick-start for C0 and G0
python bench\check_quickstart.py
```

`build.py --only TAG` filters a suite. `--spec '<JSON>'` builds a custom specification; PowerShell quoting varies, so `bench\matrix.py` is the canonical list of custom builds.

## Measurement method

- Object text/data/BSS comes from `arm-none-eabi-size`; text includes read-only tables.
- Full firmware flash is linked `.text + .data`; BSS is linked RAM after garbage collection.
- Stack comes from `-fstack-usage`; report Init, Send and worst driver helper.
- Unicorn executes the actual compiled Thumb instructions. Driver instructions include `WS2812_*` and `HueToRGB`; HAL and benchmark bodies are excluded, matching the earlier DeepSeek methodology. The total metric includes driver and HAL but excludes `bench_main`. Direct register start/stop is therefore charged to the driver while HAL start/stop bodies are not. Both metrics are reported to avoid presenting HAL exclusion as an end-to-end CPU win.
- The dynamic corpus is one frame including Init, 100 animated frames (two LEDs change each frame), 100 unchanged frames, 256 hue calls, and 1000 calls to each setter. Init and one-time setup are included in the per-frame averages. `BENCH_ACTIVE_LEDS=1` produces the separate true one-LED corpus for the MAX=4 profile.
- Baseline driver objects are preserved and never rebuilt from the optimized working source. `relink_baseline.py` replaces only benchmark/stub objects for the total-CPU comparison. Preserved baseline firmware ELFs provide the full-firmware baseline sizes; this provenance is explicit rather than a source-reproduction claim.
- Protocol frame time is `DMA slots * 1.25 us + HAL_Delay`, not an oscilloscope measurement. CPU encoding time is reported separately by instruction count. Two LEDs with 80 reset slots and no leading slots use 128 slots = 160 us; one LED uses 104 slots = 130 us.
- Comparative measurements use C0 48 MHz / ARR=59 for legacy compatibility. The runtime matrix separately covers C0 8 MHz / ARR=9 / 3-6, C0 48 MHz / ARR=59 / 18-36, and G0 64 MHz / ARR=79 / CH4 / 24-48.

## Golden-model and fault verification

Each valid matrix build executes 1006 complete DMA streams with deterministic seeded colors. Counts cycle through 1..MAX (except the explicitly fixed-count build), including shrink/grow and repeated Init. The checker compares every leading, GRB data and reset-low slot plus DMA length, destination, memory/peripheral widths and source alignment. Brightness values 0/1/127/254/255, black/white/random data, changed/unchanged frames and out-of-range setters are included.

Additional checks cover preserved colors and brightness reset, reset-window poisoning, unchanged-frame DMA retransmission without re-encoding, all 256 hue values when enabled, invalid count rejection, pre-Init Send behavior, direct-start HAL state and CCER-dependent CEN preservation, and returning `Error_Handler` paths. Timing faults include ARR, PSC, channel, preload, fast mode, PWM mode, OCxREF clear, polarity, slave/external clock, OPM, UDIS, direction/CMS, CCR duty and exclusive-channel/update-DMA activity. G0 also checks OCCS. The timeout test uses a simulated HAL tick; a stopped SysTick prevents a real timeout.

The DMA stub completes immediately for control-flow benchmarking. Because this is earlier than the subsequent update-DMA enable, the golden checker accounts for the realistic completion ordering before a repeated Init. Callback counts are asserted so this adjustment cannot hide a missing callback. The MSP helper models CubeMX DMA setup for profiles using `WS2812_INIT_DMA_CONFIG=0`. The timeout test checks the exact `ceil(slots/800)+margin` tick count.

Unicorn raises `UC_ERR_INSN_INVALID` for Cortex-M0+ WFE. WFE presence and absence of WFI are therefore checked statically in emitted code; dynamic timeout execution uses `WS2812_WAIT_EVENT=0`. WFE sleep behavior is not claimed as dynamically or silicon-tested.

There are 34 valid stream builds per compiler (34,204 streams per compiler, 68,408 total), plus two invalid-duty builds, six compile-negative builds and four C++ builds per compiler: 46 passing entries per compiler. Coverage includes the default-safe byte encoder, CH1/CH3/CH4, fixed 0/2/3, dirty-skip off, the runtime 1..4 direct-start profile, and runtime handles on TIM1 with HAL and direct start. Exact machine-readable results are in `bench\out\matrix_gcc*.json`, `summary.json` and `matrix_summary.json`.

No physical STM32, WS2812 strip, DMA mixed-width transfer, oscilloscope or logic analyzer was used. Byte-to-halfword DMA behavior and electrical timing still require target validation.
