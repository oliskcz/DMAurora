#ifndef WS2812_EXAMPLES_H
#define WS2812_EXAMPLES_H

#include "main.h"
#include "ws2812.h"

#ifdef __cplusplus
extern "C" {
#endif

void ws2812_example_one_led_start(void);
void ws2812_example_one_led_poll(void);

void ws2812_example_multi_led_start(void);
void ws2812_example_multi_led_poll(void);

void ws2812_example_brightness_start(void);
void ws2812_example_brightness_poll(void);

void ws2812_example_rainbow_start(void);
void ws2812_example_rainbow_poll(void);

#if WS2812_ENABLE_RUNTIME_HANDLES
void ws2812_example_runtime_handles_start(TIM_HandleTypeDef *timer,
                                          uint32_t channel,
                                          DMA_HandleTypeDef *dma);
void ws2812_example_runtime_handles_poll(void);
#endif

#if WS2812_ENABLE_SPI_FALLBACK
void ws2812_example_spi_no_dma_start(SPI_HandleTypeDef *spi);
void ws2812_example_spi_no_dma_poll(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* WS2812_EXAMPLES_H */
