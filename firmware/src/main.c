#include "main.h"
#include "console.h"
#include "health.h"
#include "lcd.h"
#include "FreeRTOS.h"
#include "task.h"

void start_application(void);

int main(void)
{
    HAL_Init();
    MX_GPIO_Init();
    SystemClock_Config();
    MX_USART1_UART_Init();
    console_printf("\r\nRT-Spark | Room monitor | %lu Hz | FreeRTOS %s\r\n",
                   (unsigned long)SystemCoreClock, tskKERNEL_VERSION_NUMBER);
    health_boot();
    MX_FSMC_Init();
    uint16_t panel = lcd_init();
    console_printf("LCD ID=0x%04x\r\n", (unsigned)panel);
    /* start_application completes all timed hardware probes before creating
     * any FreeRTOS objects, which can mask SysTick until the scheduler starts. */
    start_application();
    console_init();
    vTaskStartScheduler();
    Error_Handler();
}
