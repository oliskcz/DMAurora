# Migration

## Zero-argument Init

Older source uses:

```c
WS2812_Init();
```

The current API takes a count:

```c
WS2812_Init(count);
```

To keep the old call style:

```text
WS2812_ENABLE_LEGACY_INIT=1
WS2812_LED_COUNT=2
```

```c
WS2812_InitDefault();
```

`WS2812_LED_COUNT` is deprecated. New code should define `WS2812_MAX_LEDS` and call `WS2812_Init(count)`.

## Capacity and active count

| Old intent | Current setting |
|---|---|
| Fixed two LEDs | `WS2812_MAX_LEDS=2`, `Init(2)` |
| Usually one LED, may grow | `WS2812_MAX_LEDS=4`, `Init(1)` or `Init(4)` |
| Compile-time specialized count | `WS2812_FIXED_LED_COUNT=n` |

A fixed-count build accepts only that count. Do not use it for a product whose chain length changes.

## Init state

`WS2812_Init()` now:

- preserves cached RGB values
- resets brightness values to 255
- clears the active reset tail
- forces the next frame to encode

If the old code relied on brightness surviving a re-init, set brightness again.

## Timer values

Replace old hard-coded compare values with values for the actual timer clock:

| Clock | PSC | ARR | Compare 0 | Compare 1 |
|---:|---:|---:|---:|---:|
| 8 MHz | 0 | 9 | 3 | 6 |
| 48 MHz | 0 | 59 | 18 | 36 |
| 64 MHz | 0 | 79 | 24 | 48 |

On G0, verify CH4, `hdma_tim3_up` and the selected DMA IRQ.

## Leading slots

Halfword DMA requires an even number of leading slots. Older C0 code that used one leading slot must move to 0 or 2, or use byte DMA.

Most projects leave `WS2812_LEADING_SLOTS=0`.

## Reset delay

Remove application delays added only to satisfy LED reset:

```c
WS2812_Send();
HAL_Delay(1);       /* no longer needed for reset */
```

The reset tail is part of the DMA stream. Keep delays only for animation timing.

## DMA callbacks

Callbacks are installed during Init. Application code that overwrote the completion callback on every Send should remove that work.

## Timer ownership

The selected timer is dedicated to the driver. An old design that shared TIM3 with another channel or timebase must be changed.

## Profile choice

| Existing behavior | Suggested configuration |
|---|---|
| Full checking and recovery | Safe default |
| Lower flash, validation retained | `WS2812_PROFILE_COMPACT` |
| Minimum driver text and animated cost | `WS2812_PROFILE_BALANCED` |
| Direct start and nibble encoder | `WS2812_PROFILE_FASTEST` |
| Minimum profile code | `WS2812_PROFILE_SMALLEST` |

Low-overhead profiles assume CubeMX/MSP configures GPIO, DMA and interrupts.

## Runtime handles

To use application-owned timer and DMA objects:

```text
WS2812_ENABLE_RUNTIME_HANDLES=1
```

```c
WS2812_InitWithHandles(&htim4, TIM_CHANNEL_2, &hdma_tim4_up, count);
```

Later count changes:

```c
WS2812_Init(new_count);
```

The application owns timer setup, GPIO AF, DMA channel, DMA clock and IRQ. `InitWithHandles()` does not initialize them.

## Version

`WS2812_API_VERSION` is 3. The previous runtime-count API was version 2.
