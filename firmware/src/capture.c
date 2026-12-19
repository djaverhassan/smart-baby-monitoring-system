/* Spark-1 ES8388 input or a preamplified analog microphone on PMOD A0.
 * No filesystem, serial or network access in the capture path. */
#include "main.h"
#include "audio.h"

static DMA_HandleTypeDef rx;

static bool prepare_dma(DMA_HandleTypeDef *dma, DMA_Stream_TypeDef *stream,
                        uint32_t channel, IRQn_Type irq, bool tx)
{
    dma->Instance = stream;
    dma->Init.Channel = channel;
    dma->Init.Direction = tx ? DMA_MEMORY_TO_PERIPH : DMA_PERIPH_TO_MEMORY;
    dma->Init.PeriphInc = DMA_PINC_DISABLE;
    dma->Init.MemInc = tx ? DMA_MINC_DISABLE : DMA_MINC_ENABLE;
    dma->Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    dma->Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    dma->Init.Mode = DMA_CIRCULAR;
    dma->Init.Priority = DMA_PRIORITY_HIGH;
    dma->Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    if (HAL_DMA_Init(dma) != HAL_OK) return false;
    HAL_NVIC_SetPriority(irq, 6, 0);
    HAL_NVIC_EnableIRQ(irq);
    return true;
}

#ifdef MIC_ANALOG
#define CHANNELS 1
static ADC_HandleTypeDef adc;
static TIM_HandleTypeDef sample_clock;
#else
#define CHANNELS 2
static I2S_HandleTypeDef i2s;
static DMA_HandleTypeDef tx;
static uint16_t silence;
#endif

#define HALF_WORDS (AUDIO_BLOCK * CHANNELS)
static volatile uint16_t input[2 * HALF_WORDS] __attribute__((aligned(4)));

static bool finished(unsigned half)
{
    uint32_t left = __HAL_DMA_GET_COUNTER(&rx);
    return left && (half == 0 ? left <= HALF_WORDS : left > HALF_WORDS);
}

bool capture_copy(unsigned half, int16_t *pcm)
{
    if (!finished(half)) return false;
    const volatile uint16_t *data = &input[half * HALF_WORDS];
    for (unsigned i = 0; i < AUDIO_BLOCK; ++i) {
#ifdef MIC_ANALOG
        pcm[i] = (int16_t)(((int)data[i] - 2048) * 16);
#else
        pcm[i] = (int16_t)data[i * 2];  /* LINPUT1 */
#endif
    }
    return finished(half);
}

#ifdef MIC_ANALOG

bool capture_setup(void)
{
    __HAL_RCC_DMA2_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_ADC3_CLK_ENABLE();
    GPIO_InitTypeDef pin = {.Pin = GPIO_PIN_6, .Mode = GPIO_MODE_ANALOG};
    HAL_GPIO_Init(GPIOF, &pin);
    /* 84 MHz / 5250 = 16 kHz on TIM2 update. */
    sample_clock.Instance = TIM2;
    sample_clock.Init.Period = 5249;
    TIM_MasterConfigTypeDef master = {.MasterOutputTrigger = TIM_TRGO_UPDATE};
    if (HAL_TIM_Base_Init(&sample_clock) != HAL_OK ||
        HAL_TIMEx_MasterConfigSynchronization(&sample_clock, &master) != HAL_OK) return false;
    adc.Instance = ADC3;
    adc.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
    adc.Init.Resolution = ADC_RESOLUTION_12B;
    adc.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
    adc.Init.ExternalTrigConv = ADC_EXTERNALTRIGCONV_T2_TRGO;
    adc.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    adc.Init.NbrOfConversion = 1;
    adc.Init.DMAContinuousRequests = ENABLE;
    adc.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    ADC_ChannelConfTypeDef channel = {
        .Channel = ADC_CHANNEL_4, .Rank = 1, .SamplingTime = ADC_SAMPLETIME_144CYCLES
    };
    if (HAL_ADC_Init(&adc) != HAL_OK || HAL_ADC_ConfigChannel(&adc, &channel) != HAL_OK ||
        !prepare_dma(&rx, DMA2_Stream0, DMA_CHANNEL_2, DMA2_Stream0_IRQn, false)) return false;
    __HAL_LINKDMA(&adc, DMA_Handle, rx);
    return true;
}

bool capture_start(void)
{
    return HAL_ADC_Start_DMA(&adc, (uint32_t *)input, 2 * HALF_WORDS) == HAL_OK &&
           HAL_TIM_Base_Start(&sample_clock) == HAL_OK;
}

void DMA2_Stream0_IRQHandler(void) { HAL_DMA_IRQHandler(&rx); }
void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *h) { if (h == &adc) audio_boundary(0); }
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *h) { if (h == &adc) audio_boundary(1); }
void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *h) { if (h == &adc) audio_error(); }

#else

static bool setup_codec(void)
{
    /* ES8388 slave, both DAC outputs muted/off, mic pair 1 with +24 dB PGA,
     * Philips I2S, 16-bit ADC samples, MCLK/LRCK = 256. */
    static const uint8_t config[][2] = {
        {0x19,0x04}, {0x04,0xc0}, {0x03,0xff}, {0x01,0x50},
        {0x02,0x00}, {0x08,0x00}, {0x00,0x12}, {0x2b,0x80},
        {0x09,0x88}, {0x0a,0x00}, {0x0b,0x02}, {0x0c,0x0c},
        {0x0d,0x02}, {0x10,0x00}, {0x11,0x00}, {0x03,0x00}
    };
    for (unsigned i = 0; i < sizeof config / sizeof config[0]; ++i) {
        uint8_t value = config[i][1];
        if (HAL_I2C_Mem_Write(&hi2c2, 0x10 << 1, config[i][0], I2C_MEMADD_SIZE_8BIT,
                              &value, 1, 20) != HAL_OK) return false;
    }
    uint8_t format;
    return HAL_I2C_Mem_Read(&hi2c2, 0x10 << 1, 0x0c, I2C_MEMADD_SIZE_8BIT,
                            &format, 1, 20) == HAL_OK && format == 0x0c;
}

bool capture_setup(void)
{
    RCC_PeriphCLKInitTypeDef clocks = {0};
    clocks.PeriphClockSelection = RCC_PERIPHCLK_I2S;
    clocks.PLLI2S.PLLI2SN = 213;
    clocks.PLLI2S.PLLI2SR = 4;
    if (HAL_RCCEx_PeriphCLKConfig(&clocks) != HAL_OK) return false;
    __HAL_RCC_SPI3_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    GPIO_InitTypeDef pin = {.Mode = GPIO_MODE_AF_PP, .Speed = GPIO_SPEED_FREQ_VERY_HIGH,
                            .Alternate = GPIO_AF6_SPI3, .Pin = GPIO_PIN_7};
    HAL_GPIO_Init(GPIOC, &pin);             /* MCK */
    pin.Pin = GPIO_PIN_15;
    HAL_GPIO_Init(GPIOA, &pin);             /* WS */
    pin.Pin = GPIO_PIN_3 | GPIO_PIN_5;
    HAL_GPIO_Init(GPIOB, &pin);             /* CK, SD out */
    pin.Pin = GPIO_PIN_4;
    pin.Alternate = GPIO_AF7_I2S3ext;
    HAL_GPIO_Init(GPIOB, &pin);             /* ADCDAT in */

    i2s.Instance = SPI3;
    i2s.Init.Mode = I2S_MODE_MASTER_TX;
    i2s.Init.Standard = I2S_STANDARD_PHILIPS;
    i2s.Init.DataFormat = I2S_DATAFORMAT_16B;
    i2s.Init.MCLKOutput = I2S_MCLKOUTPUT_ENABLE;
    i2s.Init.AudioFreq = I2S_AUDIOFREQ_16K;
    i2s.Init.CPOL = I2S_CPOL_LOW;
    i2s.Init.ClockSource = I2S_CLOCK_PLL;
    i2s.Init.FullDuplexMode = I2S_FULLDUPLEXMODE_ENABLE;
    if (HAL_I2S_Init(&i2s) != HAL_OK ||
        !prepare_dma(&rx, DMA1_Stream2, DMA_CHANNEL_2, DMA1_Stream2_IRQn, false) ||
        !prepare_dma(&tx, DMA1_Stream7, DMA_CHANNEL_0, DMA1_Stream7_IRQn, true)) return false;
    __HAL_LINKDMA(&i2s, hdmarx, rx);
    __HAL_LINKDMA(&i2s, hdmatx, tx);
    return setup_codec();
}

bool capture_start(void)
{
    /* One zero word, repeated without pointer increment, keeps the clocks running. */
    return HAL_I2SEx_TransmitReceive_DMA(&i2s, &silence, (uint16_t *)input,
                                         2 * HALF_WORDS) == HAL_OK;
}

void DMA1_Stream2_IRQHandler(void) { HAL_DMA_IRQHandler(&rx); }
void DMA1_Stream7_IRQHandler(void) { HAL_DMA_IRQHandler(&tx); }
void HAL_I2SEx_TxRxHalfCpltCallback(I2S_HandleTypeDef *h) { if (h == &i2s) audio_boundary(0); }
void HAL_I2SEx_TxRxCpltCallback(I2S_HandleTypeDef *h) { if (h == &i2s) audio_boundary(1); }
void HAL_I2S_ErrorCallback(I2S_HandleTypeDef *h) { if (h == &i2s) audio_error(); }
#endif
