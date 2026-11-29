# DMAurora documentation

**DMA-driven WS2812B lighting for STM32C031 and STM32G071**

Start with the path that matches your job.

## I want to light one LED

1. [Getting Started](GETTING_STARTED.md)
2. [Example 1: One LED](EXAMPLES.md#example-1-one-led)
3. [Troubleshooting: Nothing lights](TROUBLESHOOTING.md#nothing-lights)

Recommended mostly-one-LED build:

```text
WS2812_PROFILE_BALANCED
WS2812_USE_DIRECT_TIM_START=1
WS2812_MAX_LEDS=4
```

plus the target compare and DMA definitions.

## I need the complete function behaviour

- [API Reference](API.md)
- [Lifecycle and state](API.md#lifecycle-and-state)
- [Error handling](API.md#error-handling)
- [Threading and interrupts](API.md#threading-and-interrupts)

## I need to configure a board

- [Configuration Guide](CONFIGURATION.md)
- [Hardware Setup](HARDWARE.md)
- [Getting Started: CubeMX](GETTING_STARTED.md)
- [Timer values](HARDWARE.md#supported-mcu-configurations)
- [DMA mappings](HARDWARE.md#dma-rules)

## I want to supply my own timer/DMA handles

- [Runtime handle setup](CONFIGURATION.md#runtime-timer-and-dma-handles)
- [API: InitWithHandles](API.md#ws2812_initwithhandles)
- [Example 0](EXAMPLES.md#example-0-use-your-own-timer-and-dma-handles)
- [Hardware requirements](HARDWARE.md#using-another-timer-at-runtime)

## I want animation examples

- [Ready-to-compile example modules](../examples/README.md)
- [Examples guide](EXAMPLES.md)
- [One LED](EXAMPLES.md#example-1-one-led)
- [Multiple LEDs](EXAMPLES.md#example-2-multiple-leds-and-runtime-growth)
- [Brightness fade](EXAMPLES.md#example-3-brightness)
- [Rainbow](EXAMPLES.md#example-4-rainbow)
- [Scheduled animation loop](EXAMPLES.md#example-5-nonblocking-animation-loop)

## I am migrating old code

- [Migration Guide](MIGRATION.md)
- [Old zero-argument Init](MIGRATION.md#old-zero-argument-init)
- [Legacy API reference](API.md#ws2812_initdefault)
- [Leading slot changes](MIGRATION.md#leading-slots)

## Something is broken

- [Troubleshooting](TROUBLESHOOTING.md)
- [Quick symptom table](TROUBLESHOOTING.md#quick-symptom-table)
- [Init enters Error_Handler](TROUBLESHOOTING.md#init-enters-error_handler)
- [Send never returns](TROUBLESHOOTING.md#send-never-returns)

## I care about size, RAM or CPU

- [Performance Guide](PERFORMANCE.md)
- [Profile choices](PERFORMANCE.md#tldr-profile-choices)
- [RAM by capacity](PERFORMANCE.md#ram-and-capacity)
- [Full optimization report](../OPTIMIZATION.md)
- [Benchmark harness](../bench/README.md)

## Recommended reading order for a new user

```text
README
  -> Getting Started
  -> Example 1
  -> API: Init / SetLED / Send
  -> Configuration profile selection
  -> Examples for the target effect
  -> Troubleshooting only if needed
```

## Key facts

| Item | Value |
|---|---|
| Public functions | `WS2812_Init`, `InitWithHandles`, `GetLedCount`, `SetLED`, `SetBrightness`, `Send`, optional legacy/Hue helpers |
| Colour input | RGB |
| Wire order | GRB |
| Slot rate | 800 kHz |
| Reset | DMA low slots, 80 default |
| Runtime count | 1..`WS2812_MAX_LEDS` |
| One-LED wire time | 130 µs with reset=80 |
| Two-LED wire time | 160 µs with reset=80 |
| Timer | TIM3 default, dedicated; runtime handles can select another timer |
| DMA | Selected timer update request |
| Data model | Static capacity, no heap |
| Tested compilers | GCC 14.3.1, GCC 13.3.1 |
| Verified matrix | 46/46 entries per compiler, 68,408 DMA streams total |
| Hardware scope | Not performed in this workspace |

## Public API quick reference

```c
void WS2812_Init(uint16_t led_count);
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
uint16_t WS2812_GetLedCount(void);
void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
void WS2812_SetBrightness(uint8_t led, uint8_t brightness);
void WS2812_Send(void);

/* Optional */
void WS2812_InitDefault(void);
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
void WS2812_Example1(void);
```

Return to the [project README](../README.md).
