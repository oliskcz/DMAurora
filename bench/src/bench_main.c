#include "main.h"
#include "ws2812.h"
#include <stddef.h>
#include <string.h>

#ifndef BENCH_MODERN_API
#define BENCH_MODERN_API 0
#endif
#ifndef BENCH_CHANNEL
#define BENCH_CHANNEL 3
#endif
#ifndef BENCH_ARR
#define BENCH_ARR 9
#endif
#ifndef BENCH_CORE_HZ
#define BENCH_CORE_HZ 8000000U
#endif
#ifndef BENCH_ACTIVE_LEDS
#define BENCH_ACTIVE_LEDS 2
#endif
#ifndef BENCH_RUNTIME_HANDLES
#define BENCH_RUNTIME_HANDLES 0
#endif
#if BENCH_CHANNEL == 1
#define BENCH_HAL_CHANNEL TIM_CHANNEL_1
#elif BENCH_CHANNEL == 2
#define BENCH_HAL_CHANNEL TIM_CHANNEL_2
#elif BENCH_CHANNEL == 3
#define BENCH_HAL_CHANNEL TIM_CHANNEL_3
#else
#define BENCH_HAL_CHANNEL TIM_CHANNEL_4
#endif

extern TIM_HandleTypeDef htim3;
extern TIM_HandleTypeDef htim1;
extern DMA_HandleTypeDef hdma_tim3_ch3;
extern DMA_HandleTypeDef hdma_tim3_up;
extern DMA_HandleTypeDef hdma_runtime;
extern volatile uint32_t bench_dma_len;
extern volatile uint32_t bench_dma_starts;
void bench_prepare_tim_handle(void);
void bench_prepare_runtime_handles(void);
void bench_prepare_dma_handle(void);
extern volatile uint32_t bench_delay_ms;

volatile uint32_t bench_case;
volatile uint32_t bench_frames;
uint8_t bench_hue_out[256][3];

__attribute__((noinline, noreturn)) void bench_end(void)
{
    for (;;) {
        __asm volatile("nop");
    }
}

static void bench_hw_init(void)
{
#if BENCH_RUNTIME_HANDLES
    TIM_TypeDef *bench_tim = TIM1;
    htim1.Instance = TIM1;
#else
    TIM_TypeDef *bench_tim = TIM3;
    htim3.Instance = TIM3;
#endif

    bench_tim->CR1 = 0U;
    bench_tim->SMCR = 0U;
    bench_tim->DIER = 0U;
    bench_tim->CCER = 0U;
    bench_tim->CCMR1 = 0U;
    bench_tim->CCMR2 = 0U;
    bench_tim->PSC = 0U;
    bench_tim->ARR = BENCH_ARR;
    bench_tim->CNT = 0U;
#if BENCH_CHANNEL == 1
    bench_tim->CCMR1 = TIM_CCMR1_OC1PE | TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1;
#elif BENCH_CHANNEL == 2
    bench_tim->CCMR1 = TIM_CCMR1_OC2PE | TIM_CCMR1_OC2M_2 | TIM_CCMR1_OC2M_1;
#elif BENCH_CHANNEL == 3
    bench_tim->CCMR2 = TIM_CCMR2_OC3PE | TIM_CCMR2_OC3M_2 | TIM_CCMR2_OC3M_1;
#else
    bench_tim->CCMR2 = TIM_CCMR2_OC4PE | TIM_CCMR2_OC4M_2 | TIM_CCMR2_OC4M_1;
#endif
    RCC->CFGR = 0U;
    SystemCoreClock = BENCH_CORE_HZ;
    bench_prepare_tim_handle();
    bench_prepare_runtime_handles();
    bench_prepare_dma_handle();
#if BENCH_MODERN_API && BENCH_RUNTIME_HANDLES
    WS2812_InitWithHandles(&htim1, BENCH_HAL_CHANNEL, &hdma_runtime, BENCH_ACTIVE_LEDS);
#elif BENCH_MODERN_API
    WS2812_Init(BENCH_ACTIVE_LEDS);
#else
    WS2812_Init();
#endif
}

void bench_main(void)
{
    uint32_t n;
    uint32_t i;
    uint32_t c;

    bench_hw_init();
    n = bench_frames;
    if (n == 0U) {
        n = 1U;
    }
    c = bench_case;
    if (c == 0U) {
        WS2812_SetBrightness(0U, 128U);
#if BENCH_ACTIVE_LEDS > 1
        WS2812_SetBrightness(1U, 255U);
#endif
        WS2812_SetLED(0U, 0x12U, 0x34U, 0x56U);
#if BENCH_ACTIVE_LEDS > 1
        WS2812_SetLED(1U, 0xFEU, 0x80U, 0x11U);
#endif
        WS2812_Send();
    } else if (c == 1U) {
        WS2812_SetBrightness(0U, 128U);
#if BENCH_ACTIVE_LEDS > 1
        WS2812_SetBrightness(1U, 255U);
#endif
        for (i = 0U; i < n; i++) {
            uint8_t a = (uint8_t)i;
            WS2812_SetLED(0U, a, (uint8_t)(a + 37U), (uint8_t)(a + 91U));
#if BENCH_ACTIVE_LEDS > 1
            WS2812_SetLED(1U, (uint8_t)(a + 173U), (uint8_t)(a + 11U), (uint8_t)(a + 229U));
#endif
            WS2812_Send();
        }
    } else if (c == 2U) {
        WS2812_SetBrightness(0U, 128U);
#if BENCH_ACTIVE_LEDS > 1
        WS2812_SetBrightness(1U, 255U);
#endif
        WS2812_SetLED(0U, 0x12U, 0x34U, 0x56U);
#if BENCH_ACTIVE_LEDS > 1
        WS2812_SetLED(1U, 0xFEU, 0x80U, 0x11U);
#endif
        for (i = 0U; i < n; i++) {
            WS2812_Send();
        }
    } else if (c == 3U) {
#if WS2812_ENABLE_HUETORGB || WS2812_ENABLE_DEMO
        for (i = 0U; i < n; i++) {
            HueToRGB((uint8_t)i, &bench_hue_out[i][0], &bench_hue_out[i][1], &bench_hue_out[i][2]);
        }
#endif
    } else if (c == 4U) {
        for (i = 0U; i < n; i++) {
#if BENCH_ACTIVE_LEDS > 1
            WS2812_SetLED((uint8_t)(i & 1U), (uint8_t)i, (uint8_t)(i >> 1), (uint8_t)(i * 7U));
#else
            WS2812_SetLED(0U, (uint8_t)i, (uint8_t)(i >> 1), (uint8_t)(i * 7U));
#endif
        }
    } else if (c == 5U) {
        for (i = 0U; i < n; i++) {
#if BENCH_ACTIVE_LEDS > 1
            WS2812_SetBrightness((uint8_t)(i & 1U), (uint8_t)i);
#else
            WS2812_SetBrightness(0U, (uint8_t)i);
#endif
        }
    } else {
        uint8_t br0 = 255U;
        uint8_t br1 = 255U;
        uint8_t r0 = 0xFFU, g0 = 0U, b0 = 0U;
        uint8_t r1 = 0U, g1 = 0xFFU, b1 = 0U;
#if BENCH_ACTIVE_LEDS == 1
        (void)br1;
        (void)r1;
        (void)g1;
        (void)b1;
#endif
        if (c == 7U) {
            br0 = br1 = 0U;
            r0 = 0xAAU; g0 = 0x55U; b0 = 0x0FU;
            r1 = 0xF0U; g1 = 0x0FU; b1 = 0xA5U;
        } else if (c == 8U) {
            r0 = g0 = b0 = r1 = g1 = b1 = 0xFFU;
        } else if (c == 9U) {
            br0 = 37U; br1 = 201U;
            r0 = 0xAAU; g0 = 0x55U; b0 = 0x0FU;
            r1 = 0xF0U; g1 = 0x0FU; b1 = 0xA5U;
        } else if (c == 10U) {
            r0 = 0x55U; g0 = 0xAAU; b0 = 0x55U;
            r1 = 0xAAU; g1 = 0x55U; b1 = 0xAAU;
        }
        WS2812_SetBrightness(0U, br0);
#if BENCH_ACTIVE_LEDS > 1
        WS2812_SetBrightness(1U, br1);
#endif
        WS2812_SetLED(0U, r0, g0, b0);
#if BENCH_ACTIVE_LEDS > 1
        WS2812_SetLED(1U, r1, g1, b1);
#endif
        WS2812_Send();
    }
    bench_end();
}
