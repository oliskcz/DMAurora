/*
 * Runtime timer/channel/DMA selection.
 *
 * Build: WS2812_ENABLE_RUNTIME_HANDLES=1, WS2812_PROFILE_BALANCED,
 *        WS2812_MAX_LEDS>=3
 *
 * The caller supplies initialized handles.  The application must also own the
 * timer GPIO AF, DMA clock and IRQ.
 */

#include "examples.h"

#if !WS2812_ENABLE_RUNTIME_HANDLES
#error "Runtime handles example requires WS2812_ENABLE_RUNTIME_HANDLES=1"
#endif

static TIM_HandleTypeDef *runtime_timer;
static DMA_HandleTypeDef *runtime_dma;
static uint32_t runtime_channel;
static uint32_t runtime_next;
static uint8_t runtime_count;
static uint8_t runtime_position;

void ws2812_example_runtime_handles_start(TIM_HandleTypeDef *timer,
                                          uint32_t channel,
                                          DMA_HandleTypeDef *dma)
{
    runtime_timer = timer;
    runtime_dma = dma;
    runtime_channel = channel;
    runtime_count = 1U;
    runtime_position = 0U;

    WS2812_InitWithHandles(runtime_timer, runtime_channel, runtime_dma, runtime_count);
    WS2812_SetLED(0U, 0U, 96U, 255U);
    WS2812_Send();

    runtime_next = HAL_GetTick();
}

void ws2812_example_runtime_handles_poll(void)
{
    uint32_t now = HAL_GetTick();

    if ((uint32_t)(now - runtime_next) < 700U)
    {
        return;
    }
    runtime_next = now;

    if (runtime_count < 3U)
    {
        runtime_count++;
        WS2812_Init(runtime_count);      /* Keeps the selected handles */
    }
    else
    {
        runtime_position = (uint8_t)((runtime_position + 1U) % runtime_count);
    }

    for (uint8_t led = 0U; led < runtime_count; led++)
    {
        uint8_t active = (uint8_t)(led == runtime_position);

        WS2812_SetLED(led,
                      (uint8_t)(active ? 0U : 0U),
                      (uint8_t)(active ? 180U : 0U),
                      (uint8_t)(active ? 255U : 8U));
    }

    WS2812_Send();
}
