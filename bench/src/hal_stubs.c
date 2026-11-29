#include "main.h"
#include "ws2812.h"
#include <stddef.h>

TIM_HandleTypeDef htim3;
TIM_HandleTypeDef htim1;
DMA_HandleTypeDef hdma_tim3_ch3;
DMA_HandleTypeDef hdma_tim3_up;
DMA_HandleTypeDef hdma_runtime;
uint32_t SystemCoreClock = 48000000U;

volatile uint32_t bench_dma_len;
volatile uint32_t bench_dma_src;
volatile uint32_t bench_dma_dst;
volatile uint32_t bench_dma_starts;
volatile uint32_t bench_dma_cplt_callbacks;
volatile uint32_t bench_dma_error_callbacks;
volatile uint32_t bench_dma_psize;
volatile uint32_t bench_dma_msize;
volatile uint32_t bench_dma_request;
volatile uint32_t bench_channel_states[4];
volatile uint32_t bench_runtime_channel_states[4];
volatile uint32_t bench_dma_aborts;
volatile uint32_t bench_pwm_starts;
volatile uint32_t bench_pwm_stops;
volatile uint32_t bench_pwm_start_status;
volatile uint32_t bench_delay_ms;
volatile uint32_t bench_delay_calls;
volatile uint32_t bench_complete_dma = 1U;
volatile uint32_t bench_dma_start_status;
volatile uint32_t bench_dma_error;
volatile uint32_t bench_tick;
volatile uint32_t bench_tick_step;
volatile uint32_t bench_tick_calls;
volatile uint32_t bench_errors;
volatile uint32_t bench_error_returns;

void *memset(void *dst, int c, size_t n)
{
    unsigned char *p = (unsigned char *)dst;
    while (n-- != 0U) {
        *p++ = (unsigned char)c;
    }
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n)
{
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    while (n-- != 0U) {
        *d++ = *s++;
    }
    return dst;
}

HAL_StatusTypeDef HAL_DMA_Init(DMA_HandleTypeDef *hdma)
{
    (void)hdma;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_DMA_DeInit(DMA_HandleTypeDef *hdma)
{
    (void)hdma;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_DMA_Abort(DMA_HandleTypeDef *hdma)
{
    (void)hdma;
    bench_dma_aborts++;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_DMA_Start_IT(DMA_HandleTypeDef *hdma,
                                   uint32_t src, uint32_t dst, uint32_t len)
{
    bench_dma_src = src;
    bench_dma_dst = dst;
    bench_dma_len = len;
    bench_dma_psize = hdma->Init.PeriphDataAlignment;
    bench_dma_msize = hdma->Init.MemDataAlignment;
    bench_dma_request = hdma->Init.Request;
    bench_dma_starts++;
    if (bench_dma_start_status != 0U) {
        return HAL_ERROR;
    }
    if (bench_dma_error != 0U && hdma->XferErrorCallback != NULL) {
        bench_dma_error_callbacks++;
        hdma->XferErrorCallback(hdma);
    } else if (bench_complete_dma != 0U && hdma->XferCpltCallback != NULL) {
        bench_dma_cplt_callbacks++;
        hdma->XferCpltCallback(hdma);
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef *htim, uint32_t channel)
{
    bench_pwm_starts++;
    if ((bench_pwm_start_status != 0U) ||
        (htim->ChannelState[channel >> 2] != HAL_TIM_CHANNEL_STATE_READY)) {
        return HAL_ERROR;
    }
    htim->ChannelState[channel >> 2] = HAL_TIM_CHANNEL_STATE_BUSY;
    htim->Instance->CCER |= (1UL << channel);
    htim->Instance->CR1 |= TIM_CR1_CEN;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef *htim, uint32_t channel)
{
    bench_pwm_stops++;
    htim->ChannelState[channel >> 2] = HAL_TIM_CHANNEL_STATE_READY;
    htim->Instance->CCER &= ~(1UL << channel);
    /* Match the checked-in STM32C0/G0 HAL: stop disables CEN unconditionally. */
    htim->Instance->CR1 &= ~TIM_CR1_CEN;
    return HAL_OK;
}

#if defined(STM32C031xx)
#define BENCH_GPIO_CONST const
#else
#define BENCH_GPIO_CONST
#endif
void HAL_GPIO_Init(GPIO_TypeDef *port, BENCH_GPIO_CONST GPIO_InitTypeDef *init)
{
    (void)port;
    (void)init;
}

void HAL_NVIC_SetPriority(IRQn_Type irq, uint32_t priority, uint32_t subpriority)
{
    (void)irq;
    (void)priority;
    (void)subpriority;
}

void HAL_NVIC_EnableIRQ(IRQn_Type irq)
{
    (void)irq;
}

void HAL_Delay(uint32_t delay)
{
    bench_delay_calls++;
    bench_delay_ms += delay;
}

uint32_t HAL_GetTick(void)
{
    bench_tick_calls++;
    bench_tick += bench_tick_step;
    return bench_tick;
}

void bench_prepare_tim_handle(void)
{
    htim3.ChannelState[0] = HAL_TIM_CHANNEL_STATE_READY;
    htim3.ChannelState[1] = HAL_TIM_CHANNEL_STATE_READY;
    htim3.ChannelState[2] = HAL_TIM_CHANNEL_STATE_READY;
    htim3.ChannelState[3] = HAL_TIM_CHANNEL_STATE_READY;
}

void bench_prepare_runtime_handles(void)
{
    htim1.ChannelState[0] = HAL_TIM_CHANNEL_STATE_READY;
    htim1.ChannelState[1] = HAL_TIM_CHANNEL_STATE_READY;
    htim1.ChannelState[2] = HAL_TIM_CHANNEL_STATE_READY;
    htim1.ChannelState[3] = HAL_TIM_CHANNEL_STATE_READY;
    hdma_runtime.Instance = DMA1_Channel1;
    hdma_runtime.Init.Request = DMA_REQUEST_TIM3_UP;
    hdma_runtime.Init.Direction = DMA_MEMORY_TO_PERIPH;
    hdma_runtime.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_runtime.Init.MemInc = DMA_MINC_ENABLE;
    hdma_runtime.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
#if WS2812_USE_BYTE_DMA
    hdma_runtime.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
#else
    hdma_runtime.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
#endif
    hdma_runtime.Init.Mode = DMA_NORMAL;
    hdma_runtime.Init.Priority = DMA_PRIORITY_HIGH;
}

void bench_prepare_dma_handle(void)
{
#if BENCH_MODERN_API
    /* Model CubeMX MX_DMA_Init/MX_TIM3_MspInit before WS2812_Init. */
    WS2812_DMA_HANDLE.Instance = WS2812_DMA_INSTANCE;
    WS2812_DMA_HANDLE.Init.Request = WS2812_DMA_REQUEST;
    WS2812_DMA_HANDLE.Init.Direction = DMA_MEMORY_TO_PERIPH;
    WS2812_DMA_HANDLE.Init.PeriphInc = DMA_PINC_DISABLE;
    WS2812_DMA_HANDLE.Init.MemInc = DMA_MINC_ENABLE;
    WS2812_DMA_HANDLE.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
#if WS2812_USE_BYTE_DMA
    WS2812_DMA_HANDLE.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
#else
    WS2812_DMA_HANDLE.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
#endif
    WS2812_DMA_HANDLE.Init.Mode = DMA_NORMAL;
    WS2812_DMA_HANDLE.Init.Priority = WS2812_DMA_PRIORITY;
#endif
}

void bench_snapshot_channel_states(void)
{
    bench_channel_states[0] = (uint32_t)htim3.ChannelState[0];
    bench_channel_states[1] = (uint32_t)htim3.ChannelState[1];
    bench_channel_states[2] = (uint32_t)htim3.ChannelState[2];
    bench_channel_states[3] = (uint32_t)htim3.ChannelState[3];
}

void bench_snapshot_runtime_states(void)
{
    bench_runtime_channel_states[0] = (uint32_t)htim1.ChannelState[0];
    bench_runtime_channel_states[1] = (uint32_t)htim1.ChannelState[1];
    bench_runtime_channel_states[2] = (uint32_t)htim1.ChannelState[2];
    bench_runtime_channel_states[3] = (uint32_t)htim1.ChannelState[3];
}

void Error_Handler(void)
{
    bench_errors++;
    if (bench_error_returns != 0U) {
        return;
    }
    for (;;) {
        __asm volatile("nop");
    }
}
