#ifndef WS2812_H
#define WS2812_H

#include <stdint.h>

#if (defined(WS2812_ENABLE_RUNTIME_HANDLES) && (WS2812_ENABLE_RUNTIME_HANDLES != 0)) || \
    (defined(WS2812_ENABLE_SPI_FALLBACK) && (WS2812_ENABLE_SPI_FALLBACK != 0))
#include "main.h"
#endif

/*
 * WS2812B driver for STM32 microcontrollers using TIMx update-DMA PWM
 * generation.  STM32C0 and STM32G0 are the verified configurations; other
 * STM32 families use the same API with their own timer/DMA/GPIO setup.
 * The original setters/demo are retained and Init adds a
 * runtime chain-length argument (use InitDefault for legacy source callers):
 *
 *   WS2812_Init
 *   WS2812_InitWithHandles(timer, channel, dma, led_count)  [runtime handles]
 *   WS2812_SetLED(led, red, green, blue)
 *   WS2812_SetBrightness(led, brightness)
 *   WS2812_Send
 *   WS2812_Example1        (only when WS2812_ENABLE_HUETORGB != 0)
 *   HueToRGB                (only when WS2812_ENABLE_HUETORGB != 0)
 *
 * Wiring assumptions:
 *   - One timer channel drives the LED data pin in PWM mode 1, high polarity.
 *   - The timer update event is the DMA request; DMA writes the compare
 *     register (CCR1..CCR4) once per PWM period.
 *   - The application initializes the timer (MX_TIMx_Init) and GPIO/MSP
 *     before calling WS2812_Init.  The default reconfigures DMA for TIMx_UP;
 *     low-overhead profiles reuse the existing MSP DMA configuration and only
 *     restore the TIM_DMA_ID_UPDATE link and callbacks.
 *   - The DMA IRQ handler must call HAL_DMA_IRQHandler(&WS2812_DMA_HANDLE).
 *     The driver enables the IRQ by default, but the vector must exist.
 *
 * Timing is NOT assumed to be 48 MHz / ARR 59.  WS2812_Init validates the
 * actual SystemCoreClock, APB1 prescaler, PSC, ARR, edge-aligned up-counting
 * mode, internal clock, PWM mode 1, compare preload, active-high polarity,
 * OCxREF-clear/OCCS, 800 kHz slot rate and compare/duty bounds against
 * WS2812_PWM_HIGH_0/1.  On
 * mismatch it calls Error_Handler().  This is a bounds/mode validator, not a
 * full electrical duty-cycle or GPIO-alternate-function validator.  Set
 * WS2812_VALIDATE_TIMING=0 only if you have verified the timer yourself.
 *
 * Known-good 800 kHz settings (PSC=0):
 *   8 MHz  clock, ARR=9  -> WS2812_PWM_HIGH_0=3,  WS2812_PWM_HIGH_1=6
 *   48 MHz clock, ARR=59 -> WS2812_PWM_HIGH_0=18, WS2812_PWM_HIGH_1=36
 *   64 MHz clock, ARR=79 -> WS2812_PWM_HIGH_0=24, WS2812_PWM_HIGH_1=48
 * The default compare values preserve the original 48 MHz / ARR=59 data-bit
 * timing.  The default leading-slot count and absence of the trailing
 * HAL_Delay() are deliberate changes from the original frame stream.
 *
 * Concurrency / blocking:
 *   - WS2812_Send() is a blocking, non-thread-safe call.  It waits for the DMA
 *     completion IRQ (event sleep by default) and must be called from one thread
 *     context with interrupts enabled and the DMA IRQ routed to
 *     WS2812_DMA_HANDLE.  Do not call it from an ISR or from two contexts.
 *   - Do not call SetLED/SetBrightness concurrently with Send.  The busy guard
 *     rejects a same-context re-entrant Send, but it is not an atomic lock
 *     across threads/ISRs; setter races are not supported.
 *   - Do not call WS2812_Init during a transfer.
 *   - Error_Handler() is expected to be fatal, but every driver failure path
 *     also returns without continuing the operation if the handler returns.
 *   - There is no default timeout.  A missing/misrouted DMA IRQ or a DMA stuck
 *     busy will block forever; use a watchdog if that failure mode matters.
 *     WS2812_SEND_TIMEOUT_MARGIN_MS can enable a frame-derived timeout; it
 *     requires a running HAL tick and a wake source.  The completion wait uses
 *     __WFE() so a completion that races the check-then-sleep window sets the
 *     event register and cannot lose the wakeup.
 *   - The selected timer (TIM3 by default, or a runtime-supplied timer) is
 *     dedicated to the LEDs.  Sharing is unsafe because of CNT=0/EGR=UG restart,
 *     ARR/PSC and update-DMA ownership.  WS2812_REQUIRE_EXCLUSIVE_TIM3 (default
 *     1) checks CR1.CEN, other CCER channel bits, DIER update-DMA and the own
 *     channel at Init, and rejects other CCER bits at Send before restart/stop.
 *
 * Compile-time configuration
 * --------------------------
 * WS2812_MAX_LEDS (default 16)
 *   Capacity of the static DMA buffer, not the active chain length.  The
 *   active count is passed to WS2812_Init(led_count) at run time and may be
 *   changed later by calling Init again.  1..255.
 *
 *   Approximate static RAM (leading=0, reset=80):
 *     MAX   halfword PWM + LED data/brightness   byte PWM + LED data/brightness
 *      8          ~592 B                                  ~317 B
 *     16         ~1016 B                                  ~549 B
 *     32         ~1864 B                                 ~1016 B
 *     64         ~3560 B                                 ~1944 B
 *    255        ~13683 B (does not fit a 12 KB C0)       ~7483 B
 *   Halfword: 2*(24*MAX + reset).  Byte: (24*MAX + reset).  Add ~5*MAX for
 *   led_data/led_brightness.  Set -DWS2812_MAX_LEDS=2 to retain a tiny
 *   two-LED footprint.  Runtime led_count changes the transmitted frame and
 *   DMA length, not the static buffer size.  Do not confuse capacity with
 *   active count.
 *
 * WS2812_Init(led_count)
 *   Runtime chain length, 1..WS2812_MAX_LEDS.  Invalid values call
 *   Error_Handler().  Init clears the active reset window, sets every cached
 *   brightness to 255, forces the next Send to re-encode, and reconfigures
 *   timer/DMA/GPIO.  Colours cached by SetLED persist across Init calls.
 *   Call Init before SetLED/SetBrightness/Send and never during a transfer.
 *   Calling Send before Init is a no-op unless the explicit
 *   WS2812_ASSUME_INITIALIZED expert option is enabled.
 *   WS2812_GetLedCount() returns the active count (0 before Init).
 *
 * WS2812_ENABLE_RUNTIME_HANDLES (default 0)
 *   Set 1 to add WS2812_InitWithHandles(timer, channel, dma, led_count).  It
 *   accepts the application's own initialized timer and DMA handles, so no
 *   timer instance, channel or DMA handle is fixed at compile time:
 *
 *     WS2812_InitWithHandles(&htim1, TIM_CHANNEL_2, &hdma_tim1_up, led_count);
 *
 *   The application must already own/configure the timer, GPIO alternate
 *   function, DMA channel, DMA clock and DMA IRQ.  This dynamic path does not
 *   call HAL_GPIO_Init/HAL_DMA_Init or enable a compile-time IRQ.  It still
 *   validates the supplied timer when WS2812_VALIDATE_TIMING=1, installs the
 *   TX callbacks on the supplied DMA handle, links TIMx_UP, and supports
 *   runtime counts.  Call it only while the driver is idle.  Changing handles
 *   while a frame is active is unsupported.
 *   When enabled, call InitWithHandles first.  Later WS2812_Init(count) calls
 *   keep the selected handles and change only the active count.  Init(count)
 *   before any handle selection reports an error; it does not silently use
 *   hidden compile-time handles.  InitWithHandles skips GPIO/DMA/NVIC setup.
 *
 * WS2812_ENABLE_SPI_FALLBACK (default 0)
 *   Adds a blocking, no-DMA transport through an SPI MOSI pin:
 *
 *     WS2812_InitSPI(led_count);
 *     WS2812_SendSPI(&hspi1);
 *
 *   Each WS2812B bit is encoded as three SPI bits (100 for 0, 110 for 1).
 *   Configure SPI as 8-bit, MSB-first, mode 0, and 2.4 MHz. The LED data input
 *   connects to MOSI; SCK/NSS are not used by the LED. WS2812_InitSPI()
 *   initializes only the cached frame, not the timer or DMA. This path does
 *   not use the TIM/DMA settings and requires stm32xx_hal_spi.c in the build.
 *   It is a separate blocking transport and must not run concurrently with
 *   WS2812_Send().
 *
 * Backward compatibility
 *   WS2812_LED_COUNT is accepted as a deprecated alias for
 *   WS2812_MAX_LEDS.  With WS2812_ENABLE_LEGACY_INIT=1 (default), the helper
 *   WS2812_InitDefault() calls WS2812_Init(WS2812_LED_COUNT) for old callers;
 *   WS2812_LED_COUNT defaults to 2 (or WS2812_MAX_LEDS when MAX is 1).
 *   New code should use WS2812_Init(count) and WS2812_MAX_LEDS.  Existing
 *   zero-argument calls must be changed to WS2812_InitDefault() or
 *   WS2812_Init(WS2812_LED_COUNT).  Set -DWS2812_ENABLE_LEGACY_INIT=0 to
 *   remove the helper.
 *
 * WS2812_API_VERSION is 4 for runtime counts, optional runtime handles and the
 * optional SPI no-DMA transport.
 *
 * WS2812_PWM_HIGH_0 / WS2812_PWM_HIGH_1 (defaults 18 / 36)
 *   Timer compare values for a 0 bit and a 1 bit.  The defaults are for
 *   48 MHz, PSC=0, ARR=59.  Override for the actual project clock:
 *     8 MHz / ARR 9  : -DWS2812_PWM_HIGH_0=3  -DWS2812_PWM_HIGH_1=6
 *     64 MHz / ARR 79: -DWS2812_PWM_HIGH_0=24 -DWS2812_PWM_HIGH_1=48
 *   WS2812_Init rejects HIGH_1 >= (ARR + 1), HIGH_0 >= HIGH_1, and compare
 *   values outside the 20-40% / 50-70% duty bands of the PWM period.  This
 *   means the defaults are rejected on an incompatible clock instead of
 *   silently producing a wrong waveform.  With byte DMA, both must also fit
 *   in 8 bits.
 *
 * WS2812_RESET_SLOTS (default 80, minimum 44)
 *   Reset-low slots kept in the DMA stream.  Because the compare preload
 *   pipeline delays the active CCR by one update, the guaranteed full-low
 *   time is (RESET_SLOTS - 2) slots:
 *     44 slots  -> 42 full slots = 52.5 us  (minimum allowed)
 *     80 slots  -> 78 full slots = 97.5 us  (conservative WS2812B default)
 *     224 slots -> 222 full slots = 277.5 us
 *   Use 44 only for strips verified to accept a ~50 us reset.  WS2812B-V5 /
 *   SK6812 often need >280 us; use 232+ slots for those.  This is a
 *   compile-time choice; the default never silently changes.
 *
 * WS2812_LEADING_SLOTS (default 0)
 *   Extra low slots before the first data bit.  0 is safe and fastest with
 *   the safe-restart path: the timer starts at CNT=0 with CCR=0, and the
 *   preload pipeline gives two initial low periods before the first data bit.
 *   Without WS2812_SAFE_RESTART, the active CCR can be stale; keep the default
 *   0 only if Init/safe restart owns the timer state.
 *   In halfword DMA mode this value must be even (0, 2, 4, ...) because the
 *   encoder writes 32-bit pairs.  Byte DMA mode accepts any value.
 *
 * WS2812_ENABLE_HUETORGB (default 1)
 *   When 1, HueToRGB() and WS2812_Example1() are compiled and declared.
 *   When 0, both implementations and declarations are omitted, saving their
 *   flash and the hue global.  Disable with:
 *     -DWS2812_ENABLE_HUETORGB=0
 *
 * WS2812_ENABLE_DIRTY_SKIP (default 1)
 *   When 1, Send() still transmits every call, but skips re-encoding if no
 *   LED colour or brightness changed since the last Send.  The DMA waveform
 *   is identical.  Set 0 to always re-encode.
 *
 * WS2812_ENABLE_SETTER_COMPARE (default 1)
 *   When 1, SetLED/SetBrightness compare against the cached value and do not
 *   mark the frame dirty when called with unchanged values.  When 0, every
 *   setter call marks the frame dirty (DeepSeek-style), which is a little
 *   faster per setter but loses the unchanged-setter optimization.  The
 *   unchanged-frame skip still works if the application does not call the
 *   setters for an unchanged frame.
 *
 * WS2812_USE_BYTE_DMA (default 0)
 *   Default 0: halfword buffer, 32-bit packed encoder, fastest send path.
 *   Set 1: byte buffer, byte-to-halfword DMA (MSIZE=BYTE, PSIZE=HALFWORD),
 *   saving about half the PWM buffer RAM.  Valid on the single-port C0/G0
 *   DMA: the ST reference manual specifies zero-extension (write B0[15:0]),
 *   not packing.  This mode is supported by the reference manual and the
 *   emulated control flow, but it is not silicon scope-verified here.
 *   Compare values must be <= 255.  Never use this mode on a DMA that packs
 *   bytes instead of zero-extending them.
 *
 * DMA / timer mapping (defaults match the original C0 driver)
 *   WS2812_DMA_HANDLE    default hdma_tim3_ch3
 *   WS2812_DMA_INSTANCE  default DMA1_Channel1
 *   WS2812_DMA_IRQ       default DMA1_Channel1_IRQn
 *   WS2812_DMA_REQUEST   default DMA_REQUEST_TIM3_UP
 *   WS2812_DMA_PRIORITY  default DMA_PRIORITY_HIGH
 *   WS2812_TIM_HANDLE    default htim3 (must be TIM3)
 *   WS2812_TIM_CHANNEL   default TIM_CHANNEL_3 (channels 1..4 supported)
 *   WS2812_GPIO_PORT     default WS2812B_GPIO_Port
 *   WS2812_GPIO_PIN      default WS2812B_Pin
 *   WS2812_GPIO_AF       default GPIO_AF1_TIM3
 *
 *   STM32C0 example (8 MHz, CH3, DMA1_Channel1):
 *     (defaults; add -DWS2812_PWM_HIGH_0=3 -DWS2812_PWM_HIGH_1=6)
 *
 *   STM32G0 example (64 MHz, CH4, hdma_tim3_up, DMA1_Channel1/IRQ1):
 *     -DWS2812_TIM_CHANNEL=TIM_CHANNEL_4
 *     -DWS2812_PWM_HIGH_0=24 -DWS2812_PWM_HIGH_1=48
 *     -DWS2812_DMA_HANDLE=hdma_tim3_up
 *     -DWS2812_DMA_INSTANCE=DMA1_Channel1
 *     -DWS2812_DMA_IRQ=DMA1_Channel1_IRQn
 *
 *   STM32G0 example (DMA1_Channel7 as in the G0 .ioc; note the checked-in
 *   G0 MSP/IRQ currently uses DMA1_Channel1, so match your generated code):
 *     -DWS2812_DMA_HANDLE=hdma_tim3_up
 *     -DWS2812_DMA_INSTANCE=DMA1_Channel7
 *     -DWS2812_DMA_IRQ=DMA1_Ch4_7_DMAMUX1_OVR_IRQn
 *   Note: DMA1_Channel7_IRQn does not exist on STM32G0; the shared vector is
 *   DMA1_Ch4_7_DMAMUX1_OVR_IRQn.  The handler must dispatch HAL_DMA_IRQHandler
 *   with the handle that actually owns the channel.  If your generated MSP
 *   uses DMA1_Channel1, use the Channel1 example above instead.
 *
 * WS2812_INIT_DMA_CLOCK (default 1)
 *   Enable the DMA1 clock in WS2812_Init before initializing the handle.  Set
 *   0 if the project already enables it via MX_DMA_Init/HAL_DMA_MspInit or if
 *   the DMA instance is not on DMA1.  The driver no longer calls
 *   HAL_DMA_DeInit(), so a project DMA MSP de-init cannot undo this clock.
 *
 * WS2812_INIT_DMA_CONFIG (default 1; 0 in low-overhead profiles)
 *   Program direction/request/increment/alignment/mode/priority and call
 *   HAL_DMA_Init.  Set to 0 only when MSP has already configured the selected
 *   TIM3 update channel with PSIZE=HALFWORD and the byte/halfword MSIZE selected
 *   for this driver.  Init still assigns the instance, links TIM3 update DMA,
 *   and installs completion/error callbacks.
 *
 * WS2812_INIT_DMA_IRQ (default 1)
 *   Set priority and enable WS2812_DMA_IRQ after HAL_DMA_Init, so a project
 *   DMA MspInit cannot silently override the driver priority.
 *   WS2812_DMA_IRQ_PRIORITY / WS2812_DMA_IRQ_SUBPRIORITY default 0 / 0.
 *
 * WS2812_VALIDATE_TIMING (default 1)
 *   Validate SystemCoreClock, APB1 divider, PSC, ARR, TIM3 instance,
 *   edge-aligned up-counting internal-clock mode, PWM mode 1, compare preload,
 *   active-high polarity, 800 kHz slot rate and compare duty bounds.  Calls
 *   Error_Handler() (typically a fatal hang) on mismatch.  The C0 project
 *   currently needs the 8 MHz / ARR 9 / 3 / 6 overrides; the G0 project needs
 *   the 64 MHz / ARR 79 / CH4 / 24 / 48 overrides.
 *
 * WS2812_WAIT_EVENT (default 1; WS2812_WAIT_WFI is an alias)
 *   Sleep in __WFE() while the DMA runs.  The event register closes the
 *   check-then-sleep race on Cortex-M0+.  Set 0 to busy-wait.  Sleeping
 *   requires the DMA IRQ to be enabled and able to run in Thread mode with
 *   interrupts enabled; the old name WS2812_WAIT_WFI is accepted as an alias.
 *
 * WS2812_SEND_TIMEOUT_MARGIN_MS (default 0, disabled)
 *   When nonzero, a Send timeout is derived from the active frame length:
 *   ceil(total_slots / 800) ms plus this margin.  On timeout the driver stops
 *   the timer, aborts DMA, clears flags and calls Error_Handler().  This
 *   requires a running HAL tick/SysTick; without one the timeout cannot fire.
 *   A watchdog is still the only guarantee for a completely missing tick or
 *   interrupt source.  This is off by default to avoid false aborts.
 *
 * WS2812_REQUIRE_EXCLUSIVE_TIM3 (default 1)
 *   Fail fast if another TIM3 channel/timer user is active instead of letting
 *   the WS2812 CNT/EGR/ARR/PSC/update-DMA operations disturb it.  Checked at
 *   Init via CR1.CEN, other CCER channel bits, own CCxE and DIER.UPDATE; at
 *   Send via other CCER channel bits.  Set 0 only if you have audited a shared
 *   timer; sharing is not otherwise supported.
 *
 * WS2812_SAFE_RESTART (default 1)
 *   At the start of Send (before encoding), stop the timer, disable update
 *   DMA, abort a stuck DMA channel, force CCR=0 and CNT=0, then issue an
 *   update event to load the preload register.  This is
 *   the recovery path that makes a blocking API safe after an interrupted
 *   frame.  Set 0 for the smaller/faster DeepSeek-style path; then
 *   reentrancy/interrupted transfers are not recovered and the first active
 *   compare value can be stale.
 *
 * WS2812_USE_DIRECT_TIM_START (default 0)
 *   Opt-in GLM-style direct CCER/CR1 start/stop.  Default 0 uses
 *   HAL_TIM_PWM_Start/Stop.  Direct mode updates the HAL channel state so
 *   later HAL calls remain coherent, preserves other channels' CCxE, and only
 *   clears CEN when no CCER CCxE bits remain set.  It assumes exclusive
 *   ownership of TIM3 in internal-clock, edge-aligned PWM mode 1 (no break
 *   input, no slave trigger, no OPM/UDIS); safe restart still resets CNT and
 *   issues an update event, so the timer is not transparent to other users.
 *   It saves the HAL PWM start/stop code chain when enabled.  TIM3 must be
 *   dedicated to WS2812 in both HAL and direct modes.
 *
 * WS2812_ENABLE_BUSY_GUARD (default 1)
 *   Reject a re-entrant Send instead of corrupting an in-flight DMA buffer.
 *
 * WS2812_ENABLE_DMA_ERROR_HANDLER (default 1)
 *   Install a DMA transfer-error callback and turn a DMA error into
 *   Error_Handler() after the wait.  Set 0 for the smallest build; then a DMA
 *   error is not reported by the driver and may block forever.
 *
 * WS2812_PROFILE_COMPACT
 *   Lower-overhead preset with timing/exclusive validation retained:
 *     WS2812_MAX_LEDS=8 (unless already defined), direct CCER/CR1 start,
 *     no safe restart, no DMA config/clock/IRQ init, no busy guard, no DMA
 *     error handler, no setter compare, no callback identity check.
 *   Dirty-frame skip, event sleep, GPIO init, the DMA reset tail and configured
 *   reset length remain enabled.  The project must configure the DMA channel,
 *   enable its clock and IRQ, Send must be single-threaded, and interrupted transfers are not
 *   recovered.  It is not the default; the default keeps all safety guards.
 *
 * WS2812_PROFILE_BALANCED
 *   Recommended size/animated-CPU preset: compact low-overhead defaults plus
 *   HAL start/stop and the unrolled four-entry pair encoder.  Timing and
 *   exclusive validation, Hue/demo and legacy Init are off.  GPIO init and DMA
 *   configuration are reused from CubeMX MSP.  Pre-Init Send guard,
 *   dirty skip, WFE and DSB remain on.  Runtime counts 1..MAX are supported.
 *
 * WS2812_PROFILE_FASTEST
 *   Balanced low-overhead defaults but direct start/stop and the packed
 *   16-entry nibble LUT with three-colour unrolling.  Use this for the lowest
 *   encoding CPU cost.  Add WS2812_USE_DIRECT_TIM_START=0 for the smaller
 *   driver-object/HAL-call variant, or WS2812_FIXED_LED_COUNT=n to specialize
 *   the frame length and loop count.
 *
 * WS2812_PROFILE_SMALLEST
 *   Compact low-overhead defaults, direct start/stop, pair LUT without colour
 *   unrolling, no timing/exclusive validation, Hue/demo or legacy Init, and no
 *   redundant GPIO init.  Runtime counts and pre-Init Send protection remain.
 *
 * Advanced measured options
 *   WS2812_FIXED_LED_COUNT (default 0): nonzero selects one active count at
 *     compile time.  WS2812_MAX_LEDS defaults to that count.  Init(count) and
 *     GetLedCount remain public, but Init rejects every other count; runtime
 *     shrink/grow is intentionally unavailable in this specialization.
 *   WS2812_ENCODER_NIBBLE_LUT (default 0, 1 in FASTEST): packed 16-entry LUT.
 *     Halfword DMA keeps 32-bit stores.  Costs 112 B more table flash than the
 *     four-entry pair LUT and reduces encoder instructions.
 *   WS2812_ENCODER_UNROLL (default 0, 1 in BALANCED): unroll three colours.
 *   WS2812_ENCODER_FRAME (default 2 in the safe build, 0 in named profiles):
 *     0 puts the outer LED loop in Send, 1 inlines the LED body into a frame
 *     helper, 2 keeps a noinline LED body in an outer-loop helper.  Modes 1/2
 *     are code-layout choices, not functional changes; only measured defaults
 *     are recommended.
 *   WS2812_INIT_GPIO (default 1; 0 in BALANCED/FASTEST/SMALLEST): skip the
 *     duplicate GPIO setup only when HAL_TIM_MspPostInit owns the correct AF.
 *   WS2812_INIT_CLEAR_UNROLL (default 2 safe, 1 named profiles): use two or one
 *     reset stores per Init loop iteration.  Reset clearing is never per Send.
 *   WS2812_CHECK_DMA_CALLBACK (default 1, 0 in low-overhead profiles): retain
 *     the DMA handle identity check in completion/error callbacks.
 *   WS2812_ASSUME_INITIALIZED (default 0): opt out of the pre-Init Send no-op
 *     guard.  This changes pre-Init behavior and is not set by named profiles.
 *     With a runtime count it requires ENCODER_FRAME=0; the frame encoder uses
 *     a do/while LED loop and would underflow on an uninitialized count.
 *   WS2812_START_FAILURE_CLEANUP (default 1; 0 in low-overhead profiles):
 *     on HAL PWM-start failure, disable update DMA, abort the armed DMA and
 *     allow a later Send to retry.  If disabled, rely on a fatal handler or
 *     the next safe restart to recover.
 *   WS2812_ENABLE_DSB (default 1): remove the pre-DMA DSB only after auditing
 *     memory/peripheral ordering.  It remains enabled in all named profiles.
 *
 * WS2812_Example1_SPEED (default 10)
 *   Demo delay is 50 / WS2812_Example1_SPEED milliseconds (default 5 ms).
 */

/* A fixed-count build specializes only the active count and DMA length.  The
 * runtime Init(count) API remains and rejects every other count.  When MAX is
 * not explicitly set, capacity follows the fixed count instead of wasting RAM. */
#if defined(WS2812_FIXED_LED_COUNT) && (WS2812_FIXED_LED_COUNT > 0) && \
    !defined(WS2812_MAX_LEDS) && !defined(WS2812_LED_COUNT)
#define WS2812_MAX_LEDS WS2812_FIXED_LED_COUNT
#endif

#ifdef WS2812_PROFILE_BALANCED
#ifndef WS2812_USE_DIRECT_TIM_START
#define WS2812_USE_DIRECT_TIM_START 0
#endif
#ifndef WS2812_ENCODER_UNROLL
#define WS2812_ENCODER_UNROLL 1
#endif
#endif

#if defined(WS2812_PROFILE_COMPACT) || defined(WS2812_PROFILE_FASTEST) || \
    defined(WS2812_PROFILE_SMALLEST) || defined(WS2812_PROFILE_BALANCED)
#define WS2812_PROFILE_LOW_OVERHEAD 1
#ifndef WS2812_MAX_LEDS
#define WS2812_MAX_LEDS 8
#endif
#ifndef WS2812_USE_DIRECT_TIM_START
#define WS2812_USE_DIRECT_TIM_START 1
#endif
#ifndef WS2812_SAFE_RESTART
#define WS2812_SAFE_RESTART 0
#endif
#ifndef WS2812_INIT_DMA_CONFIG
#define WS2812_INIT_DMA_CONFIG 0
#endif
#ifndef WS2812_INIT_DMA_CLOCK
#define WS2812_INIT_DMA_CLOCK 0
#endif
#ifndef WS2812_INIT_DMA_IRQ
#define WS2812_INIT_DMA_IRQ 0
#endif
#ifndef WS2812_ENABLE_BUSY_GUARD
#define WS2812_ENABLE_BUSY_GUARD 0
#endif
#ifndef WS2812_ENABLE_DMA_ERROR_HANDLER
#define WS2812_ENABLE_DMA_ERROR_HANDLER 0
#endif
#ifndef WS2812_ENABLE_SETTER_COMPARE
#define WS2812_ENABLE_SETTER_COMPARE 0
#endif
#ifndef WS2812_CHECK_DMA_CALLBACK
#define WS2812_CHECK_DMA_CALLBACK 0
#endif
#endif /* low-overhead profile defaults */

#if defined(WS2812_PROFILE_FASTEST) || defined(WS2812_PROFILE_SMALLEST) || \
    defined(WS2812_PROFILE_BALANCED)
#ifndef WS2812_VALIDATE_TIMING
#define WS2812_VALIDATE_TIMING 0
#endif
#ifndef WS2812_REQUIRE_EXCLUSIVE_TIM3
#define WS2812_REQUIRE_EXCLUSIVE_TIM3 0
#endif
#ifndef WS2812_ENABLE_HUETORGB
#define WS2812_ENABLE_HUETORGB 0
#endif
#ifndef WS2812_INIT_GPIO
#define WS2812_INIT_GPIO 0
#endif
#ifndef WS2812_ENABLE_LEGACY_INIT
#define WS2812_ENABLE_LEGACY_INIT 0
#endif
#endif

#ifdef WS2812_PROFILE_FASTEST
#ifndef WS2812_ENCODER_NIBBLE_LUT
#define WS2812_ENCODER_NIBBLE_LUT 1
#endif
#endif

#if defined(WS2812_LED_COUNT) && !defined(WS2812_MAX_LEDS)
#define WS2812_MAX_LEDS WS2812_LED_COUNT
#endif

#ifndef WS2812_MAX_LEDS
#define WS2812_MAX_LEDS 16
#endif

#if defined(WS2812_LED_COUNT) && (WS2812_LED_COUNT > WS2812_MAX_LEDS)
#error "WS2812_LED_COUNT exceeds WS2812_MAX_LEDS"
#endif

#ifndef WS2812_ENABLE_LEGACY_INIT
#define WS2812_ENABLE_LEGACY_INIT 1
#endif

#ifndef WS2812_FIXED_LED_COUNT
#define WS2812_FIXED_LED_COUNT 0
#endif

#ifndef WS2812_ENCODER_NIBBLE_LUT
#define WS2812_ENCODER_NIBBLE_LUT 0
#endif

#ifndef WS2812_ENCODER_UNROLL
#define WS2812_ENCODER_UNROLL 0
#endif

#ifndef WS2812_ENCODER_FRAME
#ifdef WS2812_PROFILE_LOW_OVERHEAD
#define WS2812_ENCODER_FRAME 0
#else
#define WS2812_ENCODER_FRAME 2
#endif
#endif

#ifndef WS2812_INIT_CLEAR_UNROLL
#ifdef WS2812_PROFILE_LOW_OVERHEAD
#define WS2812_INIT_CLEAR_UNROLL 1
#else
#define WS2812_INIT_CLEAR_UNROLL 2
#endif
#endif

#ifndef WS2812_ASSUME_INITIALIZED
#define WS2812_ASSUME_INITIALIZED 0
#endif

#ifndef WS2812_ENABLE_DSB
#define WS2812_ENABLE_DSB 1
#endif

#ifndef WS2812_ENABLE_RUNTIME_HANDLES
#define WS2812_ENABLE_RUNTIME_HANDLES 0
#endif

#ifndef WS2812_ENABLE_SPI_FALLBACK
#define WS2812_ENABLE_SPI_FALLBACK 0
#endif

#ifndef WS2812_SPI_TIMEOUT_MS
#define WS2812_SPI_TIMEOUT_MS 20
#endif

#ifndef WS2812_START_FAILURE_CLEANUP
#ifdef WS2812_PROFILE_LOW_OVERHEAD
#define WS2812_START_FAILURE_CLEANUP 0
#else
#define WS2812_START_FAILURE_CLEANUP 1
#endif
#endif

#if WS2812_ASSUME_INITIALIZED && !WS2812_FIXED_LED_COUNT && WS2812_ENCODER_FRAME
#error "WS2812_ASSUME_INITIALIZED with a runtime count requires WS2812_ENCODER_FRAME=0 or a nonzero fixed count"
#endif

#ifndef WS2812_PWM_HIGH_0
#define WS2812_PWM_HIGH_0 18
#endif

#ifndef WS2812_PWM_HIGH_1
#define WS2812_PWM_HIGH_1 36
#endif

#ifndef WS2812_RESET_SLOTS
#define WS2812_RESET_SLOTS 80
#endif

#ifndef WS2812_LEADING_SLOTS
#define WS2812_LEADING_SLOTS 0
#endif

#ifndef WS2812_ENABLE_HUETORGB
#define WS2812_ENABLE_HUETORGB 1
#endif

#ifndef WS2812_ENABLE_DIRTY_SKIP
#define WS2812_ENABLE_DIRTY_SKIP 1
#endif

#ifndef WS2812_ENABLE_SETTER_COMPARE
#define WS2812_ENABLE_SETTER_COMPARE 1
#endif

#ifndef WS2812_USE_BYTE_DMA
#define WS2812_USE_BYTE_DMA 0
#endif

#ifndef WS2812_DMA_HANDLE
#define WS2812_DMA_HANDLE hdma_tim3_ch3
#endif

#ifndef WS2812_DMA_INSTANCE
#define WS2812_DMA_INSTANCE DMA1_Channel1
#endif

#ifndef WS2812_DMA_IRQ
#define WS2812_DMA_IRQ DMA1_Channel1_IRQn
#endif

#ifndef WS2812_DMA_REQUEST
#define WS2812_DMA_REQUEST DMA_REQUEST_TIM3_UP
#endif

#ifndef WS2812_DMA_PRIORITY
#define WS2812_DMA_PRIORITY DMA_PRIORITY_HIGH
#endif

#ifndef WS2812_TIM_HANDLE
#define WS2812_TIM_HANDLE htim3
#endif

#ifndef WS2812_TIM_CHANNEL
#define WS2812_TIM_CHANNEL TIM_CHANNEL_3
#endif

#ifndef WS2812_GPIO_PORT
#define WS2812_GPIO_PORT WS2812B_GPIO_Port
#endif

#ifndef WS2812_GPIO_PIN
#define WS2812_GPIO_PIN WS2812B_Pin
#endif

#ifndef WS2812_GPIO_AF
#define WS2812_GPIO_AF GPIO_AF1_TIM3
#endif

#ifndef WS2812_INIT_GPIO
#define WS2812_INIT_GPIO 1
#endif

#ifndef WS2812_INIT_DMA_CONFIG
#define WS2812_INIT_DMA_CONFIG 1
#endif

#ifndef WS2812_INIT_DMA_CLOCK
#define WS2812_INIT_DMA_CLOCK 1
#endif

#ifndef WS2812_INIT_DMA_IRQ
#define WS2812_INIT_DMA_IRQ 1
#endif

#ifndef WS2812_DMA_IRQ_PRIORITY
#define WS2812_DMA_IRQ_PRIORITY 0
#endif

#ifndef WS2812_DMA_IRQ_SUBPRIORITY
#define WS2812_DMA_IRQ_SUBPRIORITY 0
#endif

#ifndef WS2812_VALIDATE_TIMING
#define WS2812_VALIDATE_TIMING 1
#endif

#ifndef WS2812_WAIT_EVENT
#ifdef WS2812_WAIT_WFI
#define WS2812_WAIT_EVENT WS2812_WAIT_WFI
#else
#define WS2812_WAIT_EVENT 1
#endif
#endif

#ifndef WS2812_WAIT_WFI
#define WS2812_WAIT_WFI WS2812_WAIT_EVENT
#endif

#ifndef WS2812_SEND_TIMEOUT_MARGIN_MS
#define WS2812_SEND_TIMEOUT_MARGIN_MS 0
#endif

#ifndef WS2812_REQUIRE_EXCLUSIVE_TIM3
#define WS2812_REQUIRE_EXCLUSIVE_TIM3 1
#endif

#ifndef WS2812_SAFE_RESTART
#define WS2812_SAFE_RESTART 1
#endif

#ifndef WS2812_USE_DIRECT_TIM_START
#define WS2812_USE_DIRECT_TIM_START 0
#endif

#ifndef WS2812_ENABLE_BUSY_GUARD
#define WS2812_ENABLE_BUSY_GUARD 1
#endif

#ifndef WS2812_ENABLE_DMA_ERROR_HANDLER
#define WS2812_ENABLE_DMA_ERROR_HANDLER 1
#endif

#ifndef WS2812_CHECK_DMA_CALLBACK
#define WS2812_CHECK_DMA_CALLBACK 1
#endif

#ifndef WS2812_Example1_SPEED
#define WS2812_Example1_SPEED 10
#endif

#ifdef __cplusplus
extern "C" {
#endif

void WS2812_Init(uint16_t led_count);
#if WS2812_ENABLE_RUNTIME_HANDLES
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
#endif
uint16_t WS2812_GetLedCount(void);
#if WS2812_ENABLE_LEGACY_INIT
void WS2812_InitDefault(void);
#endif
void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
void WS2812_SetBrightness(uint8_t led, uint8_t brightness);
void WS2812_Send(void);

#if WS2812_ENABLE_SPI_FALLBACK
void WS2812_InitSPI(uint16_t led_count);
HAL_StatusTypeDef WS2812_SendSPI(SPI_HandleTypeDef *spi);
#endif

#if WS2812_ENABLE_HUETORGB
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
void WS2812_Example1(void);
#endif

#ifdef __cplusplus
}
#endif

#ifndef WS2812_API_VERSION
#define WS2812_API_VERSION 4
#endif

#if WS2812_ENABLE_LEGACY_INIT
#ifndef WS2812_LED_COUNT
#if WS2812_FIXED_LED_COUNT
#define WS2812_LED_COUNT WS2812_FIXED_LED_COUNT
#elif WS2812_MAX_LEDS < 2
#define WS2812_LED_COUNT WS2812_MAX_LEDS
#else
#define WS2812_LED_COUNT 2
#endif
#endif
#endif

#endif /* WS2812_H */

