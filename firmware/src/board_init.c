/* RT-Spark clock, LCD, GPIO and I2C configuration adapted from BCA182 Lab 2. */
#include "main.h"
#include "health.h"

I2C_HandleTypeDef hi2c2;
UART_HandleTypeDef  huart1;
SRAM_HandleTypeDef  hsram3;

/* ============================ Clocks ===================================== */

void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = 4;
    osc.PLL.PLLN = 168;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = 7;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                    RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV4;
    clk.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5) != HAL_OK) {
        Error_Handler();
    }
}

/* ============================ GPIO ======================================= */

static void gpio_output(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState initial)
{
    GPIO_InitTypeDef g = {0};
    HAL_GPIO_WritePin(port, pin, initial);
    g.Pin = pin;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(port, &g);
}

static void gpio_input_pullup(GPIO_TypeDef *port, uint16_t pin)
{

    GPIO_InitTypeDef g = {0};
    g.Pin = pin;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(port, &g);
}

void MX_GPIO_Init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();

    /* Outputs, all LEDs off */
    gpio_output(BOARD_LED_R_GPIO_Port, BOARD_LED_R_Pin, GPIO_PIN_SET);   /* active low */
    gpio_output(BOARD_LED_B_GPIO_Port, BOARD_LED_B_Pin, GPIO_PIN_SET);
    gpio_output(LCD_RST_GPIO_Port, LCD_RST_Pin, GPIO_PIN_SET);
    gpio_output(LCD_BL_GPIO_Port, LCD_BL_Pin, GPIO_PIN_RESET);           /* backlight off */

    /* Inputs (active low) */
    gpio_input_pullup(GPIOC, KEY_ACK | KEY_TEST);
    gpio_output(GPIOB, GPIO_PIN_0, GPIO_PIN_RESET);
}

/* PB0 = TIM3_CH3. APB1 timer clock 84 MHz / 84 / 500 = 2 kHz. */
static TIM_HandleTypeDef buzzer;

void buzzer_init(void)
{
    __HAL_RCC_TIM3_CLK_ENABLE();
    buzzer.Instance = TIM3;
    buzzer.Init.Prescaler = 83;
    buzzer.Init.Period = 499;
    TIM_OC_InitTypeDef channel = {0};
    channel.OCMode = TIM_OCMODE_PWM1;
    channel.OCPolarity = TIM_OCPOLARITY_HIGH;
    if (HAL_TIM_PWM_Init(&buzzer) != HAL_OK ||
        HAL_TIM_PWM_ConfigChannel(&buzzer, &channel, TIM_CHANNEL_3) != HAL_OK ||
        HAL_TIM_PWM_Start(&buzzer, TIM_CHANNEL_3) != HAL_OK) {
        Error_Handler();
    }
    GPIO_InitTypeDef pin = {0};
    pin.Pin = GPIO_PIN_0;
    pin.Mode = GPIO_MODE_AF_PP;
    pin.Alternate = GPIO_AF2_TIM3;
    HAL_GPIO_Init(GPIOB, &pin);
}

void buzzer_set(bool on)
{
    __HAL_TIM_SET_COMPARE(&buzzer, TIM_CHANNEL_3, on ? 250U : 0U);
}

/* ============================ USART1 ===================================== */

void MX_USART1_UART_Init(void)
{
    huart1.Instance = USART1;
    huart1.Init.BaudRate = 115200;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart1) != HAL_OK) {
        Error_Handler();
    }
}

/* ============================ FSMC (LCD) ================================= */

void MX_FSMC_Init(void)
{
    FSMC_NORSRAM_TimingTypeDef read = {0};
    FSMC_NORSRAM_TimingTypeDef write = {0};

    hsram3.Instance = FSMC_NORSRAM_DEVICE;
    hsram3.Extended = FSMC_NORSRAM_EXTENDED_DEVICE;
    hsram3.Init.NSBank = FSMC_NORSRAM_BANK3;
    hsram3.Init.DataAddressMux = FSMC_DATA_ADDRESS_MUX_DISABLE;
    hsram3.Init.MemoryType = FSMC_MEMORY_TYPE_SRAM;
    hsram3.Init.MemoryDataWidth = FSMC_NORSRAM_MEM_BUS_WIDTH_8;
    hsram3.Init.BurstAccessMode = FSMC_BURST_ACCESS_MODE_DISABLE;
    hsram3.Init.WaitSignalPolarity = FSMC_WAIT_SIGNAL_POLARITY_LOW;
    hsram3.Init.WrapMode = FSMC_WRAP_MODE_DISABLE;
    hsram3.Init.WaitSignalActive = FSMC_WAIT_TIMING_BEFORE_WS;
    hsram3.Init.WriteOperation = FSMC_WRITE_OPERATION_ENABLE;
    hsram3.Init.WaitSignal = FSMC_WAIT_SIGNAL_DISABLE;
    hsram3.Init.ExtendedMode = FSMC_EXTENDED_MODE_ENABLE;
    hsram3.Init.AsynchronousWait = FSMC_ASYNCHRONOUS_WAIT_DISABLE;
    hsram3.Init.WriteBurst = FSMC_WRITE_BURST_DISABLE;
    hsram3.Init.PageSize = FSMC_PAGE_SIZE_NONE;

    /* Read (ID only): slow, ST7789 read cycle >= 450 ns */
    read.AddressSetupTime = 15;
    read.AddressHoldTime = 0;
    read.DataSetupTime = 60;
    read.BusTurnAroundDuration = 0;
    read.CLKDivision = 0;
    read.DataLatency = 0;
    read.AccessMode = FSMC_ACCESS_MODE_A;

    /* Write: ~13 HCLK = 77 ns per byte (ST7789 write cycle >= 66 ns) */
    write.AddressSetupTime = 6;
    write.AddressHoldTime = 0;
    write.DataSetupTime = 6;
    write.BusTurnAroundDuration = 0;
    write.CLKDivision = 0;
    write.DataLatency = 0;
    write.AccessMode = FSMC_ACCESS_MODE_A;

    if (HAL_SRAM_Init(&hsram3, &read, &write) != HAL_OK) {
        Error_Handler();
    }
}

void HAL_SRAM_MspInit(SRAM_HandleTypeDef *hsram)
{
    GPIO_InitTypeDef g = {0};
    (void)hsram;

    __HAL_RCC_FSMC_CLK_ENABLE();

    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    g.Alternate = GPIO_AF12_FSMC;

    /* PE7..PE10 = D4..D7 */
    g.Pin = GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10;
    HAL_GPIO_Init(GPIOE, &g);

    /* PD0 D2, PD1 D3, PD4 NOE, PD5 NWE, PD13 A18 (RS), PD14 D0, PD15 D1 */
    g.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5 |
            GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOD, &g);

    /* PG10 = NE3 (LCD chip select) */
    g.Pin = GPIO_PIN_10;
    HAL_GPIO_Init(GPIOG, &g);
}

/* ============================ I2C2 (sensors) ======================= */

void MX_I2C2_Init(void)
{
    hi2c2.Instance = I2C2;
    hi2c2.Init.ClockSpeed = 100000;
    hi2c2.Init.DutyCycle = I2C_DUTYCYCLE_2;
    hi2c2.Init.OwnAddress1 = 0;
    hi2c2.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    hi2c2.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    hi2c2.Init.OwnAddress2 = 0;
    hi2c2.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    hi2c2.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(&hi2c2) != HAL_OK) {
        Error_Handler();
    }
}

/* cppcheck-suppress constParameterPointer ; signature fixed by the HAL's weak callback */
void HAL_I2C_MspInit(I2C_HandleTypeDef *hi2c)
{
    if (hi2c->Instance == I2C2) {
        GPIO_InitTypeDef g = {0};
        /* PF0 = I2C2_SDA, PF1 = I2C2_SCL (on-board pull-ups) */
        g.Pin = GPIO_PIN_0 | GPIO_PIN_1;
        g.Mode = GPIO_MODE_AF_OD;
        g.Pull = GPIO_PULLUP;
        g.Speed = GPIO_SPEED_FREQ_HIGH;
        g.Alternate = GPIO_AF4_I2C2;
        HAL_GPIO_Init(GPIOF, &g);

        __HAL_RCC_I2C2_CLK_ENABLE();
    }
}

/* ============================ USART1 MSP ================================= */

/* cppcheck-suppress constParameterPointer ; signature fixed by the HAL's weak callback */
void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        GPIO_InitTypeDef g = {0};
        __HAL_RCC_USART1_CLK_ENABLE();
        /* PA9 = TX, PA10 = RX */
        g.Pin = GPIO_PIN_9 | GPIO_PIN_10;
        g.Mode = GPIO_MODE_AF_PP;
        g.Pull = GPIO_PULLUP;
        g.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
        g.Alternate = GPIO_AF7_USART1;
        HAL_GPIO_Init(GPIOA, &g);
    }
}

/* ============================ Error handler ============================== */

void Error_Handler(void)
{
    __disable_irq();
    /* Ignored if a fault or hook already saved a more specific cause. */
    health_record(HEALTH_ERROR, NULL, (uint32_t)__builtin_return_address(0), 0, 0, 0);
    if (buzzer.Instance != NULL) buzzer_set(false);
    __HAL_RCC_GPIOF_CLK_ENABLE();
    gpio_output(BOARD_LED_R_GPIO_Port, BOARD_LED_R_Pin, GPIO_PIN_SET);
    /* Fast blink of the on-board red LED. Before the watchdog starts this
     * continues until reset. Once it runs, the board restarts in about 2 s. */
    for (;;) {
        HAL_GPIO_TogglePin(BOARD_LED_R_GPIO_Port, BOARD_LED_R_Pin);
        for (volatile uint32_t i = 0; i < 2000000; i++) {
        }
    }
}
