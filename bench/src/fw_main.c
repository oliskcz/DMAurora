#include "main.h"
#include "ws2812.h"

TIM_HandleTypeDef htim3;
DMA_HandleTypeDef hdma_tim3_ch3;
DMA_HandleTypeDef hdma_tim3_up;

#ifndef BENCH_MODERN_API
#define BENCH_MODERN_API 0
#endif
#if !BENCH_MODERN_API
void WS2812_Example1(void);
#endif

void Error_Handler(void)
{
    for (;;) {
        __NOP();
    }
}

void DMA1_Channel1_IRQHandler(void)
{
#if defined(BENCH_DMA_UP) && BENCH_DMA_UP
    HAL_DMA_IRQHandler(&hdma_tim3_up);
#else
    HAL_DMA_IRQHandler(&hdma_tim3_ch3);
#endif
}

void DMA1_Ch4_7_DMAMUX1_OVR_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&hdma_tim3_up);
}

void HAL_MspInit(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
}

int main(void)
{
    HAL_Init();
#if BENCH_MODERN_API
    WS2812_Init(2U);
#else
    WS2812_Init();
#endif
    for (;;) {
#if WS2812_ENABLE_HUETORGB || WS2812_ENABLE_DEMO
        WS2812_Example1();
#else
        WS2812_SetLED(0U, 1U, 2U, 3U);
        WS2812_Send();
#endif
    }
}
