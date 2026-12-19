/* SPI2 has two devices. Keep the flash deselected while using the radio. */
#include "main.h"
#include "rw007.h"
#include "FreeRTOS.h"
#include "task.h"

#define CS GPIO_PIN_10
#define RESET_PIN GPIO_PIN_15
#define INTERRUPT GPIO_PIN_11
static SPI_HandleTypeDef spi;
static uint8_t incoming[RW_MAX];
static uint16_t sequence;
static volatile uint32_t edges;
static bool queued;

void EXTI15_10_IRQHandler(void)
{
    if (__HAL_GPIO_EXTI_GET_IT(INTERRUPT)) {
        __HAL_GPIO_EXTI_CLEAR_IT(INTERRUPT);
        ++edges;
    }
}

static void select_radio(bool selected)
{
    HAL_GPIO_WritePin(GPIOF, CS, selected ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

bool radio_boot(void)
{
    queued = false;
    HAL_NVIC_DisableIRQ(EXTI15_10_IRQn);
    __HAL_RCC_SPI2_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_SPI2_FORCE_RESET();
    __HAL_RCC_SPI2_RELEASE_RESET();
    GPIO_InitTypeDef pin = {.Mode = GPIO_MODE_OUTPUT_PP, .Speed = GPIO_SPEED_FREQ_HIGH};
    HAL_GPIO_WritePin(GPIOG, RESET_PIN, GPIO_PIN_RESET);
    pin.Pin = RESET_PIN;
    HAL_GPIO_Init(GPIOG, &pin);
    select_radio(false);
    pin.Pin = CS;
    HAL_GPIO_Init(GPIOF, &pin);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_12, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_13, GPIO_PIN_RESET);
    pin.Pin = GPIO_PIN_12 | GPIO_PIN_13;
    HAL_GPIO_Init(GPIOB, &pin);
    pin.Pin = INTERRUPT;
    pin.Mode = GPIO_MODE_INPUT;
    pin.Pull = GPIO_PULLDOWN;
    HAL_GPIO_Init(GPIOG, &pin);
    vTaskDelay(pdMS_TO_TICKS(105));
    HAL_GPIO_WritePin(GPIOG, RESET_PIN, GPIO_PIN_SET);
    uint32_t start = xTaskGetTickCount();
    while (HAL_GPIO_ReadPin(GPIOG, INTERRUPT) == GPIO_PIN_RESET) {
        if (xTaskGetTickCount() - start > 2000) return false;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    vTaskDelay(pdMS_TO_TICKS(210));
    pin.Mode = GPIO_MODE_IT_FALLING;
    pin.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOG, &pin);
    __HAL_GPIO_EXTI_CLEAR_IT(INTERRUPT);
    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 7, 0);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
    pin.Mode = GPIO_MODE_AF_PP;
    pin.Pull = GPIO_NOPULL;
    pin.Alternate = GPIO_AF5_SPI2;
    pin.Pin = GPIO_PIN_13;
    HAL_GPIO_Init(GPIOB, &pin);
    pin.Pin = GPIO_PIN_2 | GPIO_PIN_3;
    HAL_GPIO_Init(GPIOC, &pin);

    spi.Instance = SPI2;
    spi.Init.Mode = SPI_MODE_MASTER;
    spi.Init.Direction = SPI_DIRECTION_2LINES;
    spi.Init.DataSize = SPI_DATASIZE_8BIT;
    spi.Init.CLKPolarity = SPI_POLARITY_LOW;
    spi.Init.CLKPhase = SPI_PHASE_1EDGE;
    spi.Init.NSS = SPI_NSS_SOFT;
    spi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
    spi.Init.FirstBit = SPI_FIRSTBIT_MSB;
    spi.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    return HAL_SPI_Init(&spi) == HAL_OK;
}

static bool transfer(uint8_t *out, uint8_t *in, uint16_t n)
{
    return HAL_SPI_TransmitReceive(&spi, out, in, n, 25) == HAL_OK;
}

static bool finish_phase(void)
{
    uint32_t before = edges;
    select_radio(false);
    uint32_t start = xTaskGetTickCount();
    while (edges == before) {
        if (xTaskGetTickCount() - start >= 100) return false;
        vTaskDelay(1);
    }
    return true;
}

bool radio_pending(void)
{
    return queued || HAL_GPIO_ReadPin(GPIOG, INTERRUPT) == GPIO_PIN_RESET;
}

bool radio_exchange(uint8_t *tx, uint16_t *pending, Packet *received)
{
    /* Stage 1 negotiates length. Hold CS through the stage 2 header and data. */
    uint8_t req[RW_HEADER], resp[RW_HEADER];
    bool ready;
    uint16_t len;
    if (*pending > RW_MAX) return false;
    if (++sequence >= 65534) sequence = 1;
    *received = (Packet){0};
    rw_header(req, 1, sequence, *pending);
    select_radio(true);
    if (!transfer(req, resp, RW_HEADER) || !rw_response(resp, 3, sequence, &len, &ready)) {
        select_radio(false);
        return false;
    }
    if (!finish_phase()) return false;
    rw_header(req, 2, sequence, *pending);
    select_radio(true);
    if (!transfer(req, resp, RW_HEADER) || !rw_response(resp, 4, sequence, &len, &ready)) {
        select_radio(false);
        return false;
    }
    queued = (resp[2] >> 4) != 0;
    uint16_t send = ready ? *pending : 0;
    uint16_t size = len > send ? len : send;
    size = (size + 3U) & ~3U;
    /* A receive-only transaction must never echo the previous command. */
    static uint8_t zeros[RW_MAX];
    if (size && !transfer(send ? tx : zeros, incoming, size)) {
        select_radio(false);
        return false;
    }
    if (!finish_phase()) return false;
    if (ready) *pending = 0;
    return !len || rw_decode(received, incoming, len);
}
