# DMAurora documentation

DMA-driven WS2812B library for STM32 microcontrollers. STM32C0 and STM32G0 are the tested configurations.

- [Getting Started](GETTING_STARTED.md): CubeMX timer, DMA, IRQ and first frame.
- [API Reference](API.md): functions, parameters, state changes and failure behavior.
- [Configuration](CONFIGURATION.md): compile options, timing values and profiles.
- [Hardware Setup](HARDWARE.md): timer, DMA, reset timing and wiring requirements.
- [Examples](EXAMPLES.md): short walkthroughs and links to the example modules.
- [Performance](PERFORMANCE.md): size, RAM, instruction counts and test scope.
- [Migration](MIGRATION.md): changes from the older zero-argument API.
- [Troubleshooting](TROUBLESHOOTING.md): common hardware and configuration failures.

## Public API

```c
void WS2812_Init(uint16_t led_count);
uint16_t WS2812_GetLedCount(void);
void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue);
void WS2812_SetBrightness(uint8_t led, uint8_t brightness);
void WS2812_Send(void);

#if WS2812_ENABLE_RUNTIME_HANDLES
void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count);
#endif

#if WS2812_ENABLE_SPI_FALLBACK
void WS2812_InitSPI(uint16_t led_count);
HAL_StatusTypeDef WS2812_SendSPI(SPI_HandleTypeDef *spi);
#endif
```

Optional legacy and Hue helpers:

```c
void WS2812_InitDefault(void);
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b);
void WS2812_Example1(void);
```

## Basic sequence

```c
WS2812_Init(count);
WS2812_SetLED(0, red, green, blue);
WS2812_Send();
```

Reset and clearing are handled by the driver. Keep the selected timer and DMA channel exclusive and call `Send()` from one context.

Back to the [README](../README.md).
