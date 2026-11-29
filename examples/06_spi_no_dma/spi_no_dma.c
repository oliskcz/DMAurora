/*
 * Blocking WS2812B output through SPI MOSI without timer DMA.
 *
 * Build: WS2812_ENABLE_SPI_FALLBACK=1, WS2812_PROFILE_BALANCED,
 *        WS2812_MAX_LEDS>=1
 *
 * SPI: master, 8-bit, MSB first, mode 0, 2.4 MHz.
 * Wiring: SPI MOSI -> LED data input. SCK is not connected to the LED.
 */

#include "examples.h"

#if !WS2812_ENABLE_SPI_FALLBACK
#error "SPI example requires WS2812_ENABLE_SPI_FALLBACK=1"
#endif

static const uint8_t spi_colours[4][3] = {
    { 255,   0,   0 },
    {   0, 255,   0 },
    {   0,   0, 255 },
    { 255, 255, 255 },
};

static SPI_HandleTypeDef *spi_handle;
static uint32_t spi_next;
static uint8_t spi_index;

void ws2812_example_spi_no_dma_start(SPI_HandleTypeDef *spi)
{
    spi_handle = spi;
    spi_index = 0U;

    WS2812_InitSPI(1U);
    WS2812_SetBrightness(0U, 128U);
    WS2812_SetLED(0U,
                  spi_colours[0][0],
                  spi_colours[0][1],
                  spi_colours[0][2]);
    (void)WS2812_SendSPI(spi_handle);
    spi_next = HAL_GetTick();
}

void ws2812_example_spi_no_dma_poll(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - spi_next) < 500U)
    {
        return;
    }
    spi_next = now;

    spi_index = (uint8_t)((spi_index + 1U) & 3U);
    WS2812_SetLED(0U,
                  spi_colours[spi_index][0],
                  spi_colours[spi_index][1],
                  spi_colours[spi_index][2]);
    (void)WS2812_SendSPI(spi_handle);
}
