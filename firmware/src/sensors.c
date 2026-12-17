#include "main.h"
#include "sensors.h"
#include "FreeRTOS.h"
#include "task.h"

#define AP3216 0x1e
#define TIMEOUT_MS 15U

static bool read_reg(uint8_t dev, uint8_t reg, uint8_t *data, uint16_t count)
{
    return HAL_I2C_Mem_Read(&hi2c2, dev << 1, reg, I2C_MEMADD_SIZE_8BIT,
                            data, count, TIMEOUT_MS) == HAL_OK;
}

static bool write_reg(uint8_t dev, uint8_t reg, uint8_t value)
{
    return HAL_I2C_Mem_Write(&hi2c2, dev << 1, reg, I2C_MEMADD_SIZE_8BIT,
                             &value, 1, TIMEOUT_MS) == HAL_OK;
}

static bool read_light(Sample *sample)
{
    uint8_t mode;
    if (!read_reg(AP3216, 0x00, &mode, 1)) return false;
    static bool configured;
    if (!configured || (mode & 7) != 3) {
        configured = false;
        if (!write_reg(AP3216, 0x10, 0) || !write_reg(AP3216, 0, 3)) return false;
        vTaskDelay(pdMS_TO_TICKS(150));
        if (!read_reg(AP3216, 0, &mode, 1) || (mode & 7) != 3) return false;
        configured = true;
    }
    uint8_t data[4];
    /* Read low bytes first to latch each corresponding high byte. */
    for (unsigned i = 0; i < sizeof data; ++i) {
        if (!read_reg(AP3216, 0x0c + i, &data[i], 1)) return false;
    }
    decode_ap3216(sample, data);
    return true;
}

static bool init_motion(uint8_t addr)
{
    uint8_t id;
    if (!read_reg(addr, 0x75, &id, 1) || (id != 0xaf && id != 0xae)) return false;
    if (!write_reg(addr, 0x6b, 0x01) ||  /* wake, automatic clock */
        !write_reg(addr, 0x6c, 0x07) ||  /* accelerometer only */
        !write_reg(addr, 0x1c, 0x00)) return false;  /* +/-2 g */
    vTaskDelay(pdMS_TO_TICKS(55));
    return true;
}

static bool read_motion(Sample *sample)
{
    static uint8_t addr;
    if (!addr) {
        if (init_motion(0x68)) addr = 0x68;
        else if (init_motion(0x69)) addr = 0x69;
        else return false;
    }
    uint8_t power, axes[6];
    if (!read_reg(addr, 0x6b, &power, 1) || (power & 0x40) ||
        !read_reg(addr, 0x3b, axes, sizeof axes)) {
        addr = 0;  /* re-probe on the next sample */
        return false;
    }
    decode_icm(sample, axes);
    return true;
}

void sensors_read(Sample *sample)
{
    *sample = (Sample){0};
    (void)aht_measure(sample);
    bool light = read_light(sample);
    bool motion = read_motion(sample);
    if (!light && !motion) {
        /* Reset the STM32 peripheral after a shared bus failure. */
        __HAL_RCC_I2C2_FORCE_RESET();
        __HAL_RCC_I2C2_RELEASE_RESET();
        MX_I2C2_Init();
    }
    sample->ms = xTaskGetTickCount();
}
