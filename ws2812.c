#include "ws2812.h"

#include "main.h"

#include <stddef.h>

/*
 * WS2812B timing is expressed in timer ticks.  The driver assumes a PWM
 * period of exactly 800 kHz: (PSC + 1) * (ARR + 1) == timer_clock / 800000.
 * WS2812_Init validates that relation against the actual SystemCoreClock,
 * APB divider and selected timer registers, plus PWM mode 1/compare preload.
 * C0/G0 expose one APB timer-clock domain.
 */

#define WS2812_BITS_PER_LED 24U
#define WS2812_MAX_DATA_SLOTS (WS2812_BITS_PER_LED * WS2812_MAX_LEDS)
#define WS2812_MAX_TOTAL_SLOTS (WS2812_LEADING_SLOTS + WS2812_MAX_DATA_SLOTS + WS2812_RESET_SLOTS)
#define WS2812_MAX_HALFWORD_WORDS ((WS2812_MAX_TOTAL_SLOTS + 1U) / 2U)
#define WS2812_FIXED_TOTAL_SLOTS (WS2812_LEADING_SLOTS + \
                                  (WS2812_BITS_PER_LED * WS2812_FIXED_LED_COUNT) + \
                                  WS2812_RESET_SLOTS)
#if WS2812_FIXED_LED_COUNT
#define WS2812_ACTIVE_TOTAL_SLOTS WS2812_FIXED_TOTAL_SLOTS
#else
#define WS2812_ACTIVE_TOTAL_SLOTS ws2812_total_slots
#endif

#if WS2812_FIXED_LED_COUNT < 0 || WS2812_FIXED_LED_COUNT > 255
#error "WS2812_FIXED_LED_COUNT must be 0 (runtime) or 1..255"
#endif

#if WS2812_FIXED_LED_COUNT && (WS2812_FIXED_LED_COUNT > WS2812_MAX_LEDS)
#error "WS2812_FIXED_LED_COUNT exceeds WS2812_MAX_LEDS"
#endif

#if WS2812_MAX_LEDS < 1 || WS2812_MAX_LEDS > 255
#error "WS2812_MAX_LEDS must be between 1 and 255"
#endif

#if WS2812_RESET_SLOTS < 44
#error "WS2812_RESET_SLOTS must be at least 44 (42 guaranteed full-low slots at 800 kHz)"
#endif

#if (WS2812_LEADING_SLOTS < 0)
#error "WS2812_LEADING_SLOTS must not be negative"
#endif

#if (WS2812_USE_BYTE_DMA == 0) && ((WS2812_LEADING_SLOTS % 2) != 0)
#error "Halfword DMA mode requires an even WS2812_LEADING_SLOTS (0, 2, 4, ...)"
#endif

#if (WS2812_PWM_HIGH_0 < 1) || (WS2812_PWM_HIGH_1 <= WS2812_PWM_HIGH_0)
#error "WS2812_PWM_HIGH_0 must be >= 1 and less than WS2812_PWM_HIGH_1"
#endif

#if (WS2812_PWM_HIGH_1 > 0xFFFF)
#error "WS2812_PWM_HIGH_1 must fit the 16-bit timer compare register"
#endif

#if (WS2812_USE_BYTE_DMA != 0) && ((WS2812_PWM_HIGH_0 > 255) || (WS2812_PWM_HIGH_1 > 255))
#error "Byte DMA mode requires both PWM compare values to fit in 8 bits"
#endif

#if (WS2812_MAX_TOTAL_SLOTS > 65535U)
#error "WS2812_MAX_TOTAL_SLOTS must fit the DMA transfer-count field"
#endif

#if WS2812_ENABLE_HUETORGB && (WS2812_Example1_SPEED < 1)
#error "WS2812_Example1_SPEED must be at least 1"
#endif

#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
#error "This driver packs GRB words and PWM pairs for little-endian Cortex-M"
#endif

#define WS2812_CFG_TIM WS2812_TIM_HANDLE
#define WS2812_CFG_DMA WS2812_DMA_HANDLE
#define WS2812_CFG_CHANNEL WS2812_TIM_CHANNEL
#define WS2812_TIM_INSTANCE (WS2812_TIM.Instance)

#if WS2812_ENABLE_RUNTIME_HANDLES
static TIM_HandleTypeDef *ws2812_active_timer;
static DMA_HandleTypeDef *ws2812_active_dma;
static uint32_t ws2812_active_channel;
#define WS2812_TIM (*ws2812_active_timer)
#define WS2812_DMA (*ws2812_active_dma)
#define WS2812_CHANNEL ws2812_active_channel
#else
#define WS2812_TIM WS2812_CFG_TIM
#define WS2812_DMA WS2812_CFG_DMA
#define WS2812_CHANNEL WS2812_CFG_CHANNEL
#endif

#if (WS2812_CFG_CHANNEL != TIM_CHANNEL_1) && \
    (WS2812_CFG_CHANNEL != TIM_CHANNEL_2) && \
    (WS2812_CFG_CHANNEL != TIM_CHANNEL_3) && \
    (WS2812_CFG_CHANNEL != TIM_CHANNEL_4)
#error "WS2812_TIM_CHANNEL must be TIM_CHANNEL_1..TIM_CHANNEL_4"
#endif

#if defined(RCC_CFGR_PPRE1)
#define WS2812_RCC_PPRE RCC_CFGR_PPRE1
#define WS2812_RCC_PPRE_POS RCC_CFGR_PPRE1_Pos
#else
#define WS2812_RCC_PPRE RCC_CFGR_PPRE
#define WS2812_RCC_PPRE_POS RCC_CFGR_PPRE_Pos
#endif

#if WS2812_USE_DIRECT_TIM_START && !defined(TIM_CHANNEL_STATE_SET)
#error "Direct timer start requires the HAL TIM channel-state macros"
#endif

#if defined(TIM_SMCR_OCCS)
#define WS2812_SMCR_INVALID (TIM_SMCR_SMS | TIM_SMCR_ECE | TIM_SMCR_OCCS)
#else
#define WS2812_SMCR_INVALID (TIM_SMCR_SMS | TIM_SMCR_ECE)
#endif

#if WS2812_ENABLE_RUNTIME_HANDLES
#define WS2812_CCR_ADDR ((uint32_t)(&WS2812_TIM.Instance->CCR1 + (WS2812_CHANNEL >> 2U)))
#define WS2812_CCER_CCxE (1UL << WS2812_CHANNEL)
#define WS2812_CCER_CCxP (1UL << (WS2812_CHANNEL + 1U))
#define WS2812_TIM_DMA_CCx (TIM_DMA_CC1 << (WS2812_CHANNEL >> 2U))
#elif WS2812_CFG_CHANNEL == TIM_CHANNEL_1
#define WS2812_CCR_ADDR ((uint32_t)&WS2812_TIM.Instance->CCR1)
#define WS2812_CCER_CCxE TIM_CCER_CC1E
#define WS2812_CCER_CCxP TIM_CCER_CC1P
#define WS2812_TIM_DMA_CCx TIM_DMA_CC1
#elif WS2812_CFG_CHANNEL == TIM_CHANNEL_2
#define WS2812_CCR_ADDR ((uint32_t)&WS2812_TIM.Instance->CCR2)
#define WS2812_CCER_CCxE TIM_CCER_CC2E
#define WS2812_CCER_CCxP TIM_CCER_CC2P
#define WS2812_TIM_DMA_CCx TIM_DMA_CC2
#elif WS2812_CFG_CHANNEL == TIM_CHANNEL_3
#define WS2812_CCR_ADDR ((uint32_t)&WS2812_TIM.Instance->CCR3)
#define WS2812_CCER_CCxE TIM_CCER_CC3E
#define WS2812_CCER_CCxP TIM_CCER_CC3P
#define WS2812_TIM_DMA_CCx TIM_DMA_CC3
#else
#define WS2812_CCR_ADDR ((uint32_t)&WS2812_TIM.Instance->CCR4)
#define WS2812_CCER_CCxE TIM_CCER_CC4E
#define WS2812_CCER_CCxP TIM_CCER_CC4P
#define WS2812_TIM_DMA_CCx TIM_DMA_CC4
#endif

#define WS2812_CCER_ALL_CCxE (TIM_CCER_CC1E | TIM_CCER_CC2E | TIM_CCER_CC3E | TIM_CCER_CC4E)

#define WS2812_SLOT(bit_value) ((uint32_t)(bit_value) ? (uint32_t)WS2812_PWM_HIGH_1 : (uint32_t)WS2812_PWM_HIGH_0)

#if WS2812_USE_BYTE_DMA
#define WS2812_PAIR(bits) ((uint16_t)(WS2812_SLOT((bits) & 2U) | (WS2812_SLOT((bits) & 1U) << 8)))
#else
#define WS2812_PAIR(bits) (WS2812_SLOT((bits) & 2U) | (WS2812_SLOT((bits) & 1U) << 16))
#endif

#if !WS2812_ENABLE_RUNTIME_HANDLES
extern TIM_HandleTypeDef WS2812_CFG_TIM;
extern DMA_HandleTypeDef WS2812_CFG_DMA;
#endif

static volatile uint8_t data_sent;
#if WS2812_ENABLE_DMA_ERROR_HANDLER
static volatile uint8_t data_error;
#endif
#if WS2812_ENABLE_BUSY_GUARD
static volatile uint8_t ws2812_busy;
#endif

static uint32_t led_data[WS2812_MAX_LEDS];          /* packed little-endian G, R, B */
static uint8_t led_brightness[WS2812_MAX_LEDS];

static uint16_t ws2812_led_count;
#if !WS2812_FIXED_LED_COUNT
static uint16_t ws2812_total_slots;
#endif

#if WS2812_ENABLE_DIRTY_SKIP
static uint8_t pwm_dirty;
#endif

#if WS2812_ENABLE_HUETORGB
static uint8_t hue = 0;
#endif

#if WS2812_USE_BYTE_DMA
static uint8_t pwm_data[WS2812_MAX_TOTAL_SLOTS] __attribute__((aligned(4)));
#else
static uint32_t pwm_data[WS2812_MAX_HALFWORD_WORDS];
#endif

#if WS2812_ENABLE_SPI_FALLBACK
#define WS2812_SPI_BITS_PER_SLOT 3U
#define WS2812_SPI_BUFFER_BYTES \
    ((((uint32_t)WS2812_MAX_TOTAL_SLOTS * WS2812_SPI_BITS_PER_SLOT) + 7U) / 8U)
static uint8_t ws2812_spi_data[WS2812_SPI_BUFFER_BYTES];
#endif

#if WS2812_ENCODER_NIBBLE_LUT
/* A packed nibble row is four PWM slots.  Halfword DMA uses two 32-bit
 * words per row; byte DMA uses one.  This costs 64/128 B including the
 * replaced pair table and removes two table lookups per colour byte. */
#if WS2812_USE_BYTE_DMA
#define WS2812_NIBBLE_ROW(n) ((uint32_t)WS2812_PAIR((n) >> 2) | \
                              ((uint32_t)WS2812_PAIR(n) << 16))
static const uint32_t ws2812_nibble_lut[16] = {
#else
#define WS2812_NIBBLE_ROW(n) WS2812_PAIR((n) >> 2), WS2812_PAIR(n)
static const uint32_t ws2812_nibble_lut[32] = {
#endif
    WS2812_NIBBLE_ROW(0U),  WS2812_NIBBLE_ROW(1U),
    WS2812_NIBBLE_ROW(2U),  WS2812_NIBBLE_ROW(3U),
    WS2812_NIBBLE_ROW(4U),  WS2812_NIBBLE_ROW(5U),
    WS2812_NIBBLE_ROW(6U),  WS2812_NIBBLE_ROW(7U),
    WS2812_NIBBLE_ROW(8U),  WS2812_NIBBLE_ROW(9U),
    WS2812_NIBBLE_ROW(10U), WS2812_NIBBLE_ROW(11U),
    WS2812_NIBBLE_ROW(12U), WS2812_NIBBLE_ROW(13U),
    WS2812_NIBBLE_ROW(14U), WS2812_NIBBLE_ROW(15U),
};
#else
#if WS2812_USE_BYTE_DMA
static const uint16_t ws2812_pair_lut[4] = {
#else
static const uint32_t ws2812_pair_lut[4] = {
#endif
    WS2812_PAIR(0U), WS2812_PAIR(1U), WS2812_PAIR(2U), WS2812_PAIR(3U),
};
#endif

#if WS2812_ENCODER_FRAME == 1
#define WS2812_ENCODER_FN static inline __attribute__((always_inline)) void
#else
#define WS2812_ENCODER_FN static void __attribute__((noinline))
#endif

#if WS2812_USE_BYTE_DMA
WS2812_ENCODER_FN WS2812_EncodeLED(uint32_t packed, uint32_t scale, uint8_t *dst)
#else
WS2812_ENCODER_FN WS2812_EncodeLED(uint32_t packed, uint32_t scale, uint32_t *dst)
#endif
{
#if WS2812_ENCODER_NIBBLE_LUT || WS2812_ENCODER_UNROLL
#pragma GCC unroll 3
#endif
    for (uint32_t color = 0U; color < 3U; color++)
    {
        const uint32_t value = (packed & 0xFFU) * scale;
        packed >>= 8;

#if WS2812_ENCODER_NIBBLE_LUT
#if WS2812_USE_BYTE_DMA
        uint32_t encoded = ws2812_nibble_lut[(value >> 12) & 15U];
        dst[0] = (uint8_t)encoded;
        dst[1] = (uint8_t)(encoded >> 8);
        dst[2] = (uint8_t)(encoded >> 16);
        dst[3] = (uint8_t)(encoded >> 24);
        encoded = ws2812_nibble_lut[(value >> 8) & 15U];
        dst[4] = (uint8_t)encoded;
        dst[5] = (uint8_t)(encoded >> 8);
        dst[6] = (uint8_t)(encoded >> 16);
        dst[7] = (uint8_t)(encoded >> 24);
        dst += 8;
#else
        const uint32_t *encoded = &ws2812_nibble_lut[((value >> 12) & 15U) * 2U];
        dst[0] = encoded[0];
        dst[1] = encoded[1];
        encoded = &ws2812_nibble_lut[((value >> 8) & 15U) * 2U];
        dst[2] = encoded[0];
        dst[3] = encoded[1];
        dst += 4;
#endif
#else
#if WS2812_USE_BYTE_DMA
        uint16_t encoded = ws2812_pair_lut[(value >> 14) & 3U];
        dst[0] = (uint8_t)encoded;
        dst[1] = (uint8_t)(encoded >> 8);
        encoded = ws2812_pair_lut[(value >> 12) & 3U];
        dst[2] = (uint8_t)encoded;
        dst[3] = (uint8_t)(encoded >> 8);
        encoded = ws2812_pair_lut[(value >> 10) & 3U];
        dst[4] = (uint8_t)encoded;
        dst[5] = (uint8_t)(encoded >> 8);
        encoded = ws2812_pair_lut[(value >> 8) & 3U];
        dst[6] = (uint8_t)encoded;
        dst[7] = (uint8_t)(encoded >> 8);
        dst += 8;
#else
        dst[0] = ws2812_pair_lut[(value >> 14) & 3U];
        dst[1] = ws2812_pair_lut[(value >> 12) & 3U];
        dst[2] = ws2812_pair_lut[(value >> 10) & 3U];
        dst[3] = ws2812_pair_lut[(value >> 8) & 3U];
        dst += 4;
#endif
#endif
    }
}

#if WS2812_ENCODER_FRAME
static void __attribute__((noinline)) WS2812_EncodeFrame(uint16_t count)
{
    const uint32_t *color = led_data;
    const uint8_t *bright = led_brightness;
#if WS2812_USE_BYTE_DMA
    uint8_t *dst = &pwm_data[WS2812_LEADING_SLOTS];
#else
    uint32_t *dst = &pwm_data[WS2812_LEADING_SLOTS / 2U];
#endif
    do
    {
        WS2812_EncodeLED(*color++, (uint32_t)*bright++ + 1U, dst);
#if WS2812_USE_BYTE_DMA
        dst += WS2812_BITS_PER_LED;
#else
        dst += (WS2812_BITS_PER_LED / 2U);
#endif
    } while (--count != 0U);
}
#endif

static void WS2812_DMA_TransferComplete(DMA_HandleTypeDef *hdma)
{
#if WS2812_CHECK_DMA_CALLBACK
    if (hdma != &WS2812_DMA)
    {
        return;
    }
#else
    (void)hdma;
#endif

    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, TIM_DMA_UPDATE);
    data_sent = 1U;
}

#if WS2812_ENABLE_DMA_ERROR_HANDLER
static void WS2812_DMA_Error(DMA_HandleTypeDef *hdma)
{
#if WS2812_CHECK_DMA_CALLBACK
    if (hdma != &WS2812_DMA)
    {
        return;
    }
#else
    (void)hdma;
#endif

    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, TIM_DMA_UPDATE);
    data_error = 1U;
    data_sent = 1U;
}
#endif

#if WS2812_VALIDATE_TIMING && WS2812_ENABLE_RUNTIME_HANDLES
static uint8_t WS2812_TimerConfigIsValid(void)
{
    TIM_TypeDef *tim = WS2812_TIM_INSTANCE;
    uint32_t channel = WS2812_CHANNEL;
    uint32_t ccmr;
    uint32_t ccmr_mask;
    uint32_t ccmr_expected;
    uint32_t ppre1;
    uint32_t pclk1;
    uint32_t timer_clock;
    uint32_t slot_ticks;
    uint32_t period_ticks;

    if ((tim == NULL) ||
        ((channel != TIM_CHANNEL_1) && (channel != TIM_CHANNEL_2) &&
         (channel != TIM_CHANNEL_3) && (channel != TIM_CHANNEL_4)))
    {
        return 0U;
    }

#if WS2812_REQUIRE_EXCLUSIVE_TIM3
    if (((tim->CR1 & TIM_CR1_CEN) != 0U) ||
        (((tim->CCER & WS2812_CCER_ALL_CCxE) & ~WS2812_CCER_CCxE) != 0U))
    {
        return 0U;
    }
#endif

    if ((tim->CR1 & (TIM_CR1_CMS | TIM_CR1_DIR | TIM_CR1_OPM | TIM_CR1_UDIS)) != 0U)
    {
        return 0U;
    }
    if ((tim->SMCR & WS2812_SMCR_INVALID) != 0U)
    {
        return 0U;
    }
    if ((tim->CCER & WS2812_CCER_CCxP) != 0U)
    {
        return 0U;
    }
    if ((tim->CCER & WS2812_CCER_CCxE) != 0U)
    {
        return 0U;
    }
    if ((tim->DIER & TIM_DMA_UPDATE) != 0U)
    {
        return 0U;
    }

    /* C0/G0 expose one APB prescaler field.  Timer clock doubles when the
       APB prescaler is not /1. */
    ppre1 = (RCC->CFGR & WS2812_RCC_PPRE) >> WS2812_RCC_PPRE_POS;
    pclk1 = SystemCoreClock;
    if (ppre1 >= 4U)
    {
        pclk1 >>= (ppre1 - 3U);
    }
    timer_clock = (ppre1 < 4U) ? pclk1 : (pclk1 * 2U);

    slot_ticks = ((uint32_t)tim->PSC + 1U) * ((uint32_t)tim->ARR + 1U);
    period_ticks = (uint32_t)tim->ARR + 1U;
    if ((slot_ticks == 0U) || (slot_ticks > 1000U) ||
        ((slot_ticks * 800000U) != timer_clock))
    {
        return 0U;
    }
    if ((period_ticks == 0U) ||
        ((uint32_t)WS2812_PWM_HIGH_1 >= period_ticks))
    {
        return 0U;
    }
    if ((uint32_t)WS2812_PWM_HIGH_0 >= (uint32_t)WS2812_PWM_HIGH_1)
    {
        return 0U;
    }
    if (((uint32_t)WS2812_PWM_HIGH_0 * 100U < period_ticks * 20U) ||
        ((uint32_t)WS2812_PWM_HIGH_0 * 100U > period_ticks * 40U))
    {
        return 0U;
    }
    if (((uint32_t)WS2812_PWM_HIGH_1 * 100U < period_ticks * 50U) ||
        ((uint32_t)WS2812_PWM_HIGH_1 * 100U > period_ticks * 70U))
    {
        return 0U;
    }

    if (channel == TIM_CHANNEL_1)
    {
        ccmr = tim->CCMR1;
        ccmr_mask = TIM_CCMR1_OC1PE | TIM_CCMR1_OC1FE | TIM_CCMR1_OC1M | TIM_CCMR1_OC1CE;
        ccmr_expected = TIM_CCMR1_OC1PE | TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1;
    }
    else if (channel == TIM_CHANNEL_2)
    {
        ccmr = tim->CCMR1;
        ccmr_mask = TIM_CCMR1_OC2PE | TIM_CCMR1_OC2FE | TIM_CCMR1_OC2M | TIM_CCMR1_OC2CE;
        ccmr_expected = TIM_CCMR1_OC2PE | TIM_CCMR1_OC2M_2 | TIM_CCMR1_OC2M_1;
    }
    else if (channel == TIM_CHANNEL_3)
    {
        ccmr = tim->CCMR2;
        ccmr_mask = TIM_CCMR2_OC3PE | TIM_CCMR2_OC3FE | TIM_CCMR2_OC3M | TIM_CCMR2_OC3CE;
        ccmr_expected = TIM_CCMR2_OC3PE | TIM_CCMR2_OC3M_2 | TIM_CCMR2_OC3M_1;
    }
    else
    {
        ccmr = tim->CCMR2;
        ccmr_mask = TIM_CCMR2_OC4PE | TIM_CCMR2_OC4FE | TIM_CCMR2_OC4M | TIM_CCMR2_OC4CE;
        ccmr_expected = TIM_CCMR2_OC4PE | TIM_CCMR2_OC4M_2 | TIM_CCMR2_OC4M_1;
    }

    return (uint8_t)((ccmr & ccmr_mask) == ccmr_expected);
}
#elif WS2812_VALIDATE_TIMING
static uint8_t WS2812_TimerConfigIsValid(void)
{
    TIM_TypeDef *tim = WS2812_TIM.Instance;
    uint32_t ppre1;
    uint32_t pclk1;
    uint32_t timer_clock;
    uint32_t slot_ticks;
    uint32_t period_ticks;

    if ((tim == NULL) || (tim != TIM3))
    {
        return 0U;
    }

#if WS2812_REQUIRE_EXCLUSIVE_TIM3
    if (((tim->CR1 & TIM_CR1_CEN) != 0U) ||
        (((tim->CCER & WS2812_CCER_ALL_CCxE) & ~WS2812_CCER_CCxE) != 0U))
    {
        return 0U;
    }
#endif

    /* Reject configurations whose update/DMA rate, counting mode or output
       polarity cannot produce the intended 800 kHz, active-high waveform. */
    if ((tim->CR1 & (TIM_CR1_CMS | TIM_CR1_DIR | TIM_CR1_OPM | TIM_CR1_UDIS)) != 0U)
    {
        return 0U;
    }
    if ((tim->SMCR & WS2812_SMCR_INVALID) != 0U)
    {
        return 0U;
    }
    if ((tim->CCER & WS2812_CCER_CCxP) != 0U)
    {
        return 0U;
    }
    if ((tim->CCER & WS2812_CCER_CCxE) != 0U)
    {
        return 0U;
    }
    if ((tim->DIER & TIM_DMA_UPDATE) != 0U)
    {
        return 0U;
    }

    /* SystemCoreClock is HCLK. TIM3 is on APB1 and its clock doubles when
       the APB1 prescaler is not /1. */
    ppre1 = (RCC->CFGR & WS2812_RCC_PPRE) >> WS2812_RCC_PPRE_POS;
    pclk1 = SystemCoreClock;
    if (ppre1 >= 4U)
    {
        pclk1 >>= (ppre1 - 3U);
    }
    timer_clock = (ppre1 < 4U) ? pclk1 : (pclk1 * 2U);

    slot_ticks = ((uint32_t)tim->PSC + 1U) * ((uint32_t)tim->ARR + 1U);
    period_ticks = (uint32_t)tim->ARR + 1U;
    /* Avoid a runtime divide on Cortex-M0+: 800 kHz on any supported STM32
       clock gives at most 80 slot ticks.  Reject implausible values before the
       multiply so the comparison cannot overflow. */
    if ((slot_ticks == 0U) || (slot_ticks > 1000U) ||
        ((slot_ticks * 800000U) != timer_clock))
    {
        return 0U;
    }
    if ((period_ticks == 0U) ||
        ((uint32_t)WS2812_PWM_HIGH_1 >= period_ticks))
    {
        return 0U;
    }
    if ((uint32_t)WS2812_PWM_HIGH_0 >= (uint32_t)WS2812_PWM_HIGH_1)
    {
        return 0U;
    }
    /* Keep the compare values in a sane T0H/T1H band.  This catches the
       48 MHz defaults being reused at 64 MHz, which are electrically wrong
       even though they fit below ARR. */
    if (((uint32_t)WS2812_PWM_HIGH_0 * 100U < period_ticks * 20U) ||
        ((uint32_t)WS2812_PWM_HIGH_0 * 100U > period_ticks * 40U))
    {
        return 0U;
    }
    if (((uint32_t)WS2812_PWM_HIGH_1 * 100U < period_ticks * 50U) ||
        ((uint32_t)WS2812_PWM_HIGH_1 * 100U > period_ticks * 70U))
    {
        return 0U;
    }

#if WS2812_CHANNEL == TIM_CHANNEL_1
    if ((tim->CCMR1 & (TIM_CCMR1_OC1PE | TIM_CCMR1_OC1FE |
                       TIM_CCMR1_OC1M | TIM_CCMR1_OC1CE)) !=
        (TIM_CCMR1_OC1PE | TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1))
#elif WS2812_CHANNEL == TIM_CHANNEL_2
    if ((tim->CCMR1 & (TIM_CCMR1_OC2PE | TIM_CCMR1_OC2FE |
                       TIM_CCMR1_OC2M | TIM_CCMR1_OC2CE)) !=
        (TIM_CCMR1_OC2PE | TIM_CCMR1_OC2M_2 | TIM_CCMR1_OC2M_1))
#elif WS2812_CHANNEL == TIM_CHANNEL_3
    if ((tim->CCMR2 & (TIM_CCMR2_OC3PE | TIM_CCMR2_OC3FE |
                       TIM_CCMR2_OC3M | TIM_CCMR2_OC3CE)) !=
        (TIM_CCMR2_OC3PE | TIM_CCMR2_OC3M_2 | TIM_CCMR2_OC3M_1))
#else
    if ((tim->CCMR2 & (TIM_CCMR2_OC4PE | TIM_CCMR2_OC4FE |
                       TIM_CCMR2_OC4M | TIM_CCMR2_OC4CE)) !=
        (TIM_CCMR2_OC4PE | TIM_CCMR2_OC4M_2 | TIM_CCMR2_OC4M_1))
#endif
    {
        return 0U;
    }

    return 1U;
}
#endif /* WS2812_VALIDATE_TIMING */

#if WS2812_USE_DIRECT_TIM_START
static void WS2812_PWM_Start(void)
{
    /* Equivalent to HAL_TIM_PWM_Start in internal-clock PWM mode 1:
       enable the channel output, then the counter.  Advanced timers also need
       their main output enabled.  Keep HAL channel state coherent. */
    WS2812_TIM.Instance->CCER |= WS2812_CCER_CCxE;
#if WS2812_ENABLE_RUNTIME_HANDLES
    if (IS_TIM_BREAK_INSTANCE(WS2812_TIM_INSTANCE) != RESET)
    {
        __HAL_TIM_MOE_ENABLE(&WS2812_TIM);
    }
#endif
    WS2812_TIM.Instance->CR1 |= TIM_CR1_CEN;
    TIM_CHANNEL_STATE_SET(&WS2812_TIM, WS2812_CHANNEL, HAL_TIM_CHANNEL_STATE_BUSY);
}

static void WS2812_PWM_Stop(void)
{
    WS2812_TIM.Instance->CCER &= ~WS2812_CCER_CCxE;
    TIM_CHANNEL_STATE_SET(&WS2812_TIM, WS2812_CHANNEL, HAL_TIM_CHANNEL_STATE_READY);
#if WS2812_ENABLE_RUNTIME_HANDLES
    if (IS_TIM_BREAK_INSTANCE(WS2812_TIM_INSTANCE) != RESET)
    {
        __HAL_TIM_MOE_DISABLE(&WS2812_TIM);
    }
#endif
    if ((WS2812_TIM.Instance->CCER & WS2812_CCER_ALL_CCxE) == 0U)
    {
        WS2812_TIM.Instance->CR1 &= ~TIM_CR1_CEN;
    }
}
#else
static HAL_StatusTypeDef WS2812_PWM_Start(void)
{
    return HAL_TIM_PWM_Start(&WS2812_TIM, WS2812_CHANNEL);
}

static void WS2812_PWM_Stop(void)
{
    (void)HAL_TIM_PWM_Stop(&WS2812_TIM, WS2812_CHANNEL);
}
#endif /* WS2812_USE_DIRECT_TIM_START */

#if WS2812_REQUIRE_EXCLUSIVE_TIM3
static uint8_t WS2812_OtherChannelsEnabled(void)
{
    return (uint8_t)(((WS2812_TIM_INSTANCE->CCER & WS2812_CCER_ALL_CCxE) &
                      ~WS2812_CCER_CCxE) != 0U);
}
#endif

#if WS2812_INIT_GPIO
static void __attribute__((noinline)) WS2812_GPIO_Config(void)
{
    GPIO_InitTypeDef gpio;
    gpio.Pin = WS2812_GPIO_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = WS2812_GPIO_AF;
    HAL_GPIO_Init(WS2812_GPIO_PORT, &gpio);
}
#endif

static void WS2812_InitCommon(uint16_t led_count, uint8_t configure)
{
    uint16_t data_end;

    (void)configure;

#if WS2812_FIXED_LED_COUNT
    if (led_count != (uint16_t)WS2812_FIXED_LED_COUNT)
#else
    if ((led_count == 0U) || (led_count > (uint16_t)WS2812_MAX_LEDS))
#endif
    {
        Error_Handler();
        return;
    }

#if WS2812_ENABLE_BUSY_GUARD
    if (ws2812_busy != 0U)
    {
        Error_Handler();
        return;
    }
#endif

#if WS2812_REQUIRE_EXCLUSIVE_TIM3 && !WS2812_VALIDATE_TIMING
    if (((WS2812_TIM_INSTANCE->CR1 & TIM_CR1_CEN) != 0U) ||
        ((WS2812_TIM_INSTANCE->CCER & WS2812_CCER_CCxE) != 0U) ||
        (WS2812_OtherChannelsEnabled() != 0U) ||
        ((WS2812_TIM_INSTANCE->DIER & TIM_DMA_UPDATE) != 0U))
    {
        Error_Handler();
        return;
    }
#endif

#if WS2812_VALIDATE_TIMING
    if (WS2812_TimerConfigIsValid() == 0U)
    {
        Error_Handler();
        return;
    }
#endif

    if (configure != 0U)
    {
        WS2812_DMA.Instance = WS2812_DMA_INSTANCE;

#if WS2812_INIT_DMA_CLOCK
        __HAL_RCC_DMA1_CLK_ENABLE();
#endif
    }

#if WS2812_SAFE_RESTART
    /* Do not use HAL_DMA_DeInit() here: a project HAL_DMA_MspDeInit() may
       disable the DMA clock or IRQ.  Abort leaves the project ownership and
       clock/IRQ settings intact; HAL_DMA_Init() below reconfigures the
       channel.  Init is still required before the first Send. */
    (void)HAL_DMA_Abort(&WS2812_DMA);
#endif

    __HAL_TIM_DISABLE(&WS2812_TIM);
    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, TIM_DMA_UPDATE);
    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, WS2812_TIM_DMA_CCx);

#if WS2812_INIT_DMA_CONFIG
    if (configure != 0U)
    {
        WS2812_DMA.Init.Request = WS2812_DMA_REQUEST;
        WS2812_DMA.Init.Direction = DMA_MEMORY_TO_PERIPH;
        WS2812_DMA.Init.PeriphInc = DMA_PINC_DISABLE;
        WS2812_DMA.Init.MemInc = DMA_MINC_ENABLE;
        WS2812_DMA.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
#if WS2812_USE_BYTE_DMA
        WS2812_DMA.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
#else
        WS2812_DMA.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
#endif
        WS2812_DMA.Init.Mode = DMA_NORMAL;
        WS2812_DMA.Init.Priority = WS2812_DMA_PRIORITY;

        if (HAL_DMA_Init(&WS2812_DMA) != HAL_OK)
        {
            Error_Handler();
            return;
        }
    }
#endif

    __HAL_LINKDMA(&WS2812_TIM, hdma[TIM_DMA_ID_UPDATE], WS2812_DMA);

    /* The handle is exclusively owned by this driver, so callbacks are
     * invariant after Init and do not need to be rewritten on every frame. */
    WS2812_DMA.XferCpltCallback = WS2812_DMA_TransferComplete;
    WS2812_DMA.XferHalfCpltCallback = NULL;
#if WS2812_ENABLE_DMA_ERROR_HANDLER
    WS2812_DMA.XferErrorCallback = WS2812_DMA_Error;
#else
    WS2812_DMA.XferErrorCallback = NULL;
#endif

#if WS2812_INIT_DMA_IRQ
    if (configure != 0U)
    {
        /* Apply NVIC settings after HAL_DMA_Init(), because a project DMA
           MspInit may set its own priority/enable. */
        HAL_NVIC_SetPriority(WS2812_DMA_IRQ, WS2812_DMA_IRQ_PRIORITY,
                             WS2812_DMA_IRQ_SUBPRIORITY);
        HAL_NVIC_EnableIRQ(WS2812_DMA_IRQ);
    }
#endif

#if WS2812_INIT_GPIO
    if (configure != 0U)
    {
        WS2812_GPIO_Config();
    }
#endif

    for (uint32_t led = 0U; led < WS2812_MAX_LEDS; led++)
    {
        led_brightness[led] = 255U;
    }

    ws2812_led_count = led_count;
#if WS2812_FIXED_LED_COUNT
    data_end = (uint16_t)(WS2812_FIXED_TOTAL_SLOTS - WS2812_RESET_SLOTS);
#else
    data_end = (uint16_t)(WS2812_LEADING_SLOTS +
                          (WS2812_BITS_PER_LED * led_count));
    ws2812_total_slots = (uint16_t)(data_end + WS2812_RESET_SLOTS);
#endif

#if WS2812_USE_BYTE_DMA
    uint32_t clear = 0U;
#if WS2812_INIT_CLEAR_UNROLL == 2
    for (; (clear + 1U) < WS2812_RESET_SLOTS; clear += 2U)
    {
        pwm_data[data_end + clear] = 0U;
        pwm_data[data_end + clear + 1U] = 0U;
    }
#endif
    for (; clear < WS2812_RESET_SLOTS; clear++)
    {
        pwm_data[data_end + clear] = 0U;
    }
#else
    uint32_t *tail = &pwm_data[data_end / 2U];
    uint32_t clear = 0U;
    const uint32_t clear_words = (WS2812_RESET_SLOTS + 1U) / 2U;
#if WS2812_INIT_CLEAR_UNROLL == 2
    for (; (clear + 1U) < clear_words; clear += 2U)
    {
        tail[clear] = 0U;
        tail[clear + 1U] = 0U;
    }
#endif
    for (; clear < clear_words; clear++)
    {
        tail[clear] = 0U;
    }
#endif

#if WS2812_ENABLE_DIRTY_SKIP
    pwm_dirty = 1U;
#endif

    data_sent = 0U;
#if WS2812_ENABLE_DMA_ERROR_HANDLER
    data_error = 0U;
#endif
#if WS2812_ENABLE_BUSY_GUARD
    ws2812_busy = 0U;
#endif

    __HAL_TIM_SET_COMPARE(&WS2812_TIM, WS2812_CHANNEL, 0U);
    __HAL_TIM_SET_COUNTER(&WS2812_TIM, 0U);
}

#if WS2812_ENABLE_RUNTIME_HANDLES
static uint8_t WS2812_CountIsValid(uint16_t led_count)
{
#if WS2812_FIXED_LED_COUNT
    return (uint8_t)(led_count == (uint16_t)WS2812_FIXED_LED_COUNT);
#else
    return (uint8_t)((led_count != 0U) && (led_count <= (uint16_t)WS2812_MAX_LEDS));
#endif
}

void WS2812_Init(uint16_t led_count)
{
    if ((ws2812_active_timer == NULL) || (ws2812_active_dma == NULL))
    {
        /* Runtime-handle mode: call WS2812_InitWithHandles() first. */
        Error_Handler();
        return;
    }
    if (WS2812_CountIsValid(led_count) == 0U)
    {
        Error_Handler();
        return;
    }
    WS2812_InitCommon(led_count, 0U);
}

void WS2812_InitWithHandles(TIM_HandleTypeDef *timer, uint32_t channel,
                            DMA_HandleTypeDef *dma, uint16_t led_count)
{
    if ((timer == NULL) || (timer->Instance == NULL) || (dma == NULL) ||
        (dma->Instance == NULL) ||
        ((channel != TIM_CHANNEL_1) && (channel != TIM_CHANNEL_2) &&
         (channel != TIM_CHANNEL_3) && (channel != TIM_CHANNEL_4)) ||
        (WS2812_CountIsValid(led_count) == 0U))
    {
        Error_Handler();
        return;
    }

#if WS2812_ENABLE_BUSY_GUARD
    if (ws2812_busy != 0U)
    {
        Error_Handler();
        return;
    }
#endif

    ws2812_active_timer = timer;
    ws2812_active_dma = dma;
    ws2812_active_channel = channel;
    WS2812_InitCommon(led_count, 0U);
}
#else
void WS2812_Init(uint16_t led_count)
{
    WS2812_InitCommon(led_count, 1U);
}
#endif

#if WS2812_ENABLE_SPI_FALLBACK
void WS2812_InitSPI(uint16_t led_count)
{
#if WS2812_FIXED_LED_COUNT
    if (led_count != (uint16_t)WS2812_FIXED_LED_COUNT)
#else
    if ((led_count == 0U) || (led_count > (uint16_t)WS2812_MAX_LEDS))
#endif
    {
        Error_Handler();
        return;
    }

#if WS2812_ENABLE_BUSY_GUARD
    if (ws2812_busy != 0U)
    {
        Error_Handler();
        return;
    }
#endif

    for (uint32_t led = 0U; led < WS2812_MAX_LEDS; led++)
    {
        led_brightness[led] = 255U;
    }

    ws2812_led_count = led_count;
#if !WS2812_FIXED_LED_COUNT
    ws2812_total_slots = (uint16_t)(WS2812_LEADING_SLOTS +
                                    (WS2812_BITS_PER_LED * led_count) +
                                    WS2812_RESET_SLOTS);
#endif
#if WS2812_ENABLE_DIRTY_SKIP
    pwm_dirty = 1U;
#endif
}

HAL_StatusTypeDef WS2812_SendSPI(SPI_HandleTypeDef *spi)
{
    uint16_t count;
    uint32_t out_bits;
    uint16_t out_bytes;
    uint16_t acc = 0U;
    uint8_t used = 0U;
    uint8_t *out = ws2812_spi_data;

    if ((spi == NULL) || (ws2812_led_count == 0U))
    {
        return HAL_ERROR;
    }

#if WS2812_ENABLE_BUSY_GUARD
    if (ws2812_busy != 0U)
    {
        return HAL_BUSY;
    }
#endif

    count = ws2812_led_count;
    out_bits = (uint32_t)(WS2812_LEADING_SLOTS +
                          (WS2812_BITS_PER_LED * count) +
                          WS2812_RESET_SLOTS) * WS2812_SPI_BITS_PER_SLOT;
    out_bytes = (uint16_t)((out_bits + 7U) / 8U);
    if (out_bytes > WS2812_SPI_BUFFER_BYTES)
    {
        return HAL_ERROR;
    }

#define WS2812_SPI_APPEND3(bits3)                                            \
    do                                                                       \
    {                                                                        \
        acc = (uint16_t)((acc << 3U) | (uint16_t)(bits3));                   \
        used = (uint8_t)(used + 3U);                                         \
        if (used >= 8U)                                                      \
        {                                                                    \
            used = (uint8_t)(used - 8U);                                     \
            *out++ = (uint8_t)(acc >> used);                                 \
            acc &= (uint16_t)((1U << used) - 1U);                            \
        }                                                                    \
    } while (0)

    for (uint32_t slot = (uint32_t)WS2812_LEADING_SLOTS; slot != 0U; slot--)
    {
        WS2812_SPI_APPEND3(0U);
    }

    for (uint16_t led = 0U; led < count; led++)
    {
        const uint32_t scale = (uint32_t)led_brightness[led] + 1U;
        uint32_t packed = led_data[led];

        for (uint32_t colour = 0U; colour < 3U; colour++)
        {
            uint8_t value = (uint8_t)((((packed & 0xFFU) * scale) >> 8U));

            packed >>= 8U;
            for (uint32_t bit = 0U; bit < 8U; bit++)
            {
                WS2812_SPI_APPEND3((value & 0x80U) != 0U ? 6U : 4U);
                value = (uint8_t)(value << 1U);
            }
        }
    }

    for (uint32_t slot = (uint32_t)WS2812_RESET_SLOTS; slot != 0U; slot--)
    {
        WS2812_SPI_APPEND3(0U);
    }

    if (used != 0U)
    {
        *out++ = (uint8_t)(acc << (8U - used));
    }

#undef WS2812_SPI_APPEND3

    return HAL_SPI_Transmit(spi, ws2812_spi_data, out_bytes,
                            (uint32_t)WS2812_SPI_TIMEOUT_MS);
}
#endif

uint16_t WS2812_GetLedCount(void)
{
    return ws2812_led_count;
}

#if WS2812_ENABLE_LEGACY_INIT
void WS2812_InitDefault(void)
{
    WS2812_Init((uint16_t)WS2812_LED_COUNT);
}
#endif

void WS2812_SetLED(uint8_t led, uint8_t red, uint8_t green, uint8_t blue)
{
    uint32_t packed;

    if (led >= ws2812_led_count)
    {
        return;
    }

    packed = (uint32_t)green | ((uint32_t)red << 8) | ((uint32_t)blue << 16);

#if WS2812_ENABLE_DIRTY_SKIP && WS2812_ENABLE_SETTER_COMPARE
    if (led_data[led] == packed)
    {
        return;
    }
#endif

    led_data[led] = packed;
#if WS2812_ENABLE_DIRTY_SKIP
    pwm_dirty = 1U;
#endif
}

void WS2812_SetBrightness(uint8_t led, uint8_t brightness)
{
    if (led >= ws2812_led_count)
    {
        return;
    }

#if WS2812_ENABLE_DIRTY_SKIP && WS2812_ENABLE_SETTER_COMPARE
    if (led_brightness[led] == brightness)
    {
        return;
    }
#endif

    led_brightness[led] = brightness;
#if WS2812_ENABLE_DIRTY_SKIP
    pwm_dirty = 1U;
#endif
}

void WS2812_Send(void)
{
    uint16_t count;

#if !WS2812_ASSUME_INITIALIZED
    if (ws2812_led_count == 0U)
    {
        return;
    }
#endif

#if WS2812_FIXED_LED_COUNT
    count = (uint16_t)WS2812_FIXED_LED_COUNT;
#else
    count = ws2812_led_count;
#endif

#if WS2812_ENABLE_BUSY_GUARD
    if (ws2812_busy != 0U)
    {
        return;
    }
    ws2812_busy = 1U;
#endif

#if WS2812_REQUIRE_EXCLUSIVE_TIM3
    /* Refuse foreign channels before safe restart writes CCR/CNT/EGR or HAL
       stop code can disturb another user. */
    if (WS2812_OtherChannelsEnabled() != 0U)
    {
#if WS2812_ENABLE_BUSY_GUARD
        ws2812_busy = 0U;
#endif
        Error_Handler();
        return;
    }
#endif

#if WS2812_SAFE_RESTART
    /* Idempotent recovery before touching the PWM buffer: stop a previous
       frame, drop a stuck DMA and a pending completion IRQ, and force a
       known-low active compare value before re-arming. */
    WS2812_PWM_Stop();
    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, TIM_DMA_UPDATE);
    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, WS2812_TIM_DMA_CCx);
    (void)HAL_DMA_Abort(&WS2812_DMA);
    __HAL_TIM_SET_COMPARE(&WS2812_TIM, WS2812_CHANNEL, 0U);
    __HAL_TIM_SET_COUNTER(&WS2812_TIM, 0U);
    WS2812_TIM.Instance->EGR = TIM_EGR_UG;
    __HAL_TIM_CLEAR_FLAG(&WS2812_TIM, TIM_FLAG_UPDATE);
#endif

#if WS2812_ENABLE_DIRTY_SKIP
    if (pwm_dirty != 0U)
    {
#endif
#if WS2812_ENCODER_FRAME
        WS2812_EncodeFrame(count);
#else
        const uint32_t *color = led_data;
        const uint8_t *bright = led_brightness;
#if WS2812_USE_BYTE_DMA
        uint8_t *dst = &pwm_data[WS2812_LEADING_SLOTS];
#else
        uint32_t *dst = &pwm_data[WS2812_LEADING_SLOTS / 2U];
#endif
        for (uint32_t led = 0U; led < count; led++)
        {
            WS2812_EncodeLED(*color++, (uint32_t)*bright++ + 1U, dst);
#if WS2812_USE_BYTE_DMA
            dst += WS2812_BITS_PER_LED;
#else
            dst += (WS2812_BITS_PER_LED / 2U);
#endif
        }
#endif
#if WS2812_ENABLE_DIRTY_SKIP
        pwm_dirty = 0U;
    }
#endif

    /* The CPU writes the DMA buffer; make those stores visible before the
       DMA channel is armed.  Cortex-M0+ has no data cache. */
#if WS2812_ENABLE_DSB
    __DSB();
#endif

    data_sent = 0U;
#if WS2812_ENABLE_DMA_ERROR_HANDLER
    data_error = 0U;
#endif

    if (HAL_DMA_Start_IT(&WS2812_DMA,
                         (uint32_t)pwm_data,
                         WS2812_CCR_ADDR,
                         WS2812_ACTIVE_TOTAL_SLOTS) != HAL_OK)
    {
#if WS2812_ENABLE_BUSY_GUARD
        ws2812_busy = 0U;
#endif
        Error_Handler();
        return;
    }

    __HAL_TIM_CLEAR_FLAG(&WS2812_TIM, TIM_FLAG_UPDATE);
    __HAL_TIM_ENABLE_DMA(&WS2812_TIM, TIM_DMA_UPDATE);
#if WS2812_USE_DIRECT_TIM_START
    WS2812_PWM_Start();
#else
    if (WS2812_PWM_Start() != HAL_OK)
    {
#if WS2812_START_FAILURE_CLEANUP
        __HAL_TIM_DISABLE_DMA(&WS2812_TIM, TIM_DMA_UPDATE);
        (void)HAL_DMA_Abort(&WS2812_DMA);
        data_sent = 0U;
#if WS2812_ENABLE_DMA_ERROR_HANDLER
        data_error = 0U;
#endif
#endif
#if WS2812_ENABLE_BUSY_GUARD
        ws2812_busy = 0U;
#endif
        Error_Handler();
        return;
    }
#endif

#if WS2812_SEND_TIMEOUT_MARGIN_MS > 0
    {
        uint32_t timeout_start = HAL_GetTick();
        /* ceil(slots / 800), exact for the enforced 0..65535 slot range.
         * 82/65536 is slightly above 1/800, so one downward correction is
         * sufficient; the final comparison rounds up a partial millisecond.
         * This avoids __aeabi_uidiv and all 64-bit math on Cortex-M0+. */
        uint32_t timeout_ms = ((uint32_t)WS2812_ACTIVE_TOTAL_SLOTS * 82U) >> 16;
        if ((timeout_ms != 0U) && ((timeout_ms * 800U) > (uint32_t)WS2812_ACTIVE_TOTAL_SLOTS))
        {
            timeout_ms--;
        }
        if ((timeout_ms * 800U) < (uint32_t)WS2812_ACTIVE_TOTAL_SLOTS)
        {
            timeout_ms++;
        }
        timeout_ms += (uint32_t)WS2812_SEND_TIMEOUT_MARGIN_MS;

        while (data_sent == 0U)
        {
            if ((uint32_t)(HAL_GetTick() - timeout_start) >= timeout_ms)
            {
                if (data_sent == 0U)
                {
                    WS2812_PWM_Stop();
                    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, TIM_DMA_UPDATE);
                    __HAL_TIM_DISABLE_DMA(&WS2812_TIM, WS2812_TIM_DMA_CCx);
                    (void)HAL_DMA_Abort(&WS2812_DMA);
                    __HAL_TIM_SET_COMPARE(&WS2812_TIM, WS2812_CHANNEL, 0U);
                    __HAL_TIM_SET_COUNTER(&WS2812_TIM, 0U);
                    __HAL_TIM_CLEAR_FLAG(&WS2812_TIM, TIM_FLAG_UPDATE);
#if WS2812_ENABLE_BUSY_GUARD
                    ws2812_busy = 0U;
#endif
                    Error_Handler();
                    return;
                }
            }
#if WS2812_WAIT_EVENT
            __WFE();
#endif
        }
    }
#else
    while (data_sent == 0U)
    {
#if WS2812_WAIT_EVENT
        __WFE();
#endif
    }
#endif

    WS2812_PWM_Stop();

#if WS2812_ENABLE_BUSY_GUARD
    ws2812_busy = 0U;
#endif

#if WS2812_ENABLE_DMA_ERROR_HANDLER
    if (data_error != 0U)
    {
        data_error = 0U;
        Error_Handler();
    }
#endif
}

#if WS2812_ENABLE_HUETORGB
void HueToRGB(uint8_t h, uint8_t *r, uint8_t *g, uint8_t *b)
{
    uint16_t x = (uint16_t)h * 3U;

    if (x < 255U)
    {
        *r = (uint8_t)(255U - x);
        *g = (uint8_t)x;
        *b = 0U;
    }
    else if (x < 510U)
    {
        x -= 255U;
        *r = 0U;
        *g = (uint8_t)(255U - x);
        *b = (uint8_t)x;
    }
    else
    {
        x -= 510U;
        *r = (uint8_t)x;
        *g = 0U;
        *b = (uint8_t)(255U - x);
    }
}

void WS2812_Example1(void)
{
    uint8_t r;
    uint8_t g;
    uint8_t b;

    if (ws2812_led_count == 0U)
    {
        return;
    }

    HueToRGB(hue, &r, &g, &b);
    WS2812_SetLED(0U, r, g, b);

    if (ws2812_led_count > 1U)
    {
        HueToRGB((uint8_t)(hue + 128U), &r, &g, &b);
        WS2812_SetLED(1U, r, g, b);
    }

    WS2812_Send();
    hue++;
    HAL_Delay(50U / WS2812_Example1_SPEED);
}
#endif /* WS2812_ENABLE_HUETORGB */



