/* Spark-1 routes the AHT21 to GPIO, outside the hardware I2C pin pairs.
 * Single master, open-drain signaling. TIM6 runs at 1 MHz from APB1. */
#include "main.h"
#include "sensors.h"
#include "FreeRTOS.h"
#include "task.h"

#define SCL GPIO_PIN_0
#define SDA GPIO_PIN_1
#define AHT_WRITE (0x38U << 1)
#define AHT_READ  (AHT_WRITE | 1U)

static TIM_HandleTypeDef timer;

void aht_init(void)
{
    __HAL_RCC_TIM6_CLK_ENABLE();
    timer.Instance = TIM6;
    timer.Init.Prescaler = 83;
    timer.Init.Period = 65535;
    if (HAL_TIM_Base_Init(&timer) != HAL_OK || HAL_TIM_Base_Start(&timer) != HAL_OK) {
        Error_Handler();
    }
    GPIO_InitTypeDef pin = {0};
    pin.Pin = SCL | SDA;
    pin.Mode = GPIO_MODE_OUTPUT_OD;
    pin.Pull = GPIO_PULLUP;
    pin.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_WritePin(GPIOE, pin.Pin, GPIO_PIN_SET);
    HAL_GPIO_Init(GPIOE, &pin);
}

static uint16_t micros(void)
{
    return (uint16_t)__HAL_TIM_GET_COUNTER(&timer);
}

static void pause_bus(void)
{
    uint16_t start = micros();
    while ((uint16_t)(micros() - start) < 5U) {}
}

static void line(uint16_t pin, bool release)
{
    HAL_GPIO_WritePin(GPIOE, pin, release ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static bool high(uint16_t pin)
{
    return HAL_GPIO_ReadPin(GPIOE, pin) == GPIO_PIN_SET;
}

static bool raise_clock(void)
{
    line(SCL, true);
    uint16_t start = micros();
    while (!high(SCL)) {
        if ((uint16_t)(micros() - start) >= 500U) return false;
    }
    pause_bus();
    return true;
}

static void stop(void)
{
    line(SCL, false);
    line(SDA, false);
    pause_bus();
    (void)raise_clock();
    line(SDA, true);
    pause_bus();
}

static bool start_bus(void)
{
    line(SDA, true);
    if (!raise_clock()) return false;
    if (!high(SDA)) {
        /* Finish a possible interrupted read after an MCU reset. */
        for (unsigned i = 0; i < 9 && !high(SDA); ++i) {
            line(SCL, false);
            pause_bus();
            if (!raise_clock()) return false;
        }
        stop();
        if (!high(SDA) || !high(SCL)) return false;
    }
    line(SDA, false);
    pause_bus();
    line(SCL, false);
    return true;
}

static bool clock_bit(bool release, bool *sample)
{
    line(SDA, release);
    pause_bus();
    if (!raise_clock()) return false;
    if (sample) *sample = high(SDA);
    line(SCL, false);
    return true;
}

static bool send_byte(uint8_t data)
{
    for (unsigned mask = 0x80; mask; mask >>= 1) {
        if (!clock_bit((data & mask) != 0, NULL)) return false;
    }
    bool nack;
    return clock_bit(true, &nack) && !nack;
}

static bool read_bytes(uint8_t *data, unsigned len)
{
    bool ok = start_bus() && send_byte(AHT_READ);
    for (unsigned i = 0; ok && i < len; ++i) {
        uint8_t value = 0;
        for (unsigned b = 0; b < 8; ++b) {
            bool bit;
            ok = clock_bit(true, &bit);
            if (!ok) break;
            value = (uint8_t)((value << 1) | bit);
        }
        data[i] = value;
        if (ok) ok = clock_bit(i + 1 == len, NULL);  /* NACK the final byte */
    }
    stop();
    return ok;
}

static bool command(uint8_t a, uint8_t b, uint8_t c)
{
    bool ok = start_bus() && send_byte(AHT_WRITE) &&
              send_byte(a) && send_byte(b) && send_byte(c);
    stop();
    return ok;
}

static bool calibrate(void)
{
    uint8_t status;
    if (!read_bytes(&status, 1) || (status & 0x80)) return false;
    if ((status & 0x18) == 0x18) return true;

    /* AHT21 register initialization preserves the factory trim bytes. */
    static const uint8_t regs[] = {0x1b, 0x1c, 0x1e};
    for (unsigned i = 0; i < sizeof regs; ++i) {
        uint8_t trim[3];
        if (!command(regs[i], 0, 0)) return false;
        vTaskDelay(pdMS_TO_TICKS(6));
        if (!read_bytes(trim, 3) || !command(0xb0 | regs[i], trim[1], trim[2])) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(11));
    }
    return read_bytes(&status, 1) && (status & 0x98) == 0x18;
}

bool aht_measure(Sample *sample)
{
    static bool ready;
    if (!ready) {
        if (!calibrate()) return false;
        vTaskDelay(pdMS_TO_TICKS(11));
    }
    ready = false;
    if (!command(0xac, 0x33, 0x00)) return false;
    vTaskDelay(pdMS_TO_TICKS(85));
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        uint8_t frame[7];
        if (!read_bytes(frame, sizeof frame)) return false;
        if (!(frame[0] & 0x80)) {
            ready = decode_aht21(sample, frame);
            return ready;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return false;
}
