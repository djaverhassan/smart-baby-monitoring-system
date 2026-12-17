/* Hardware smoke test independent of sensor wiring. */
#include "main.h"
#include "lcd.h"
#include "console.h"
#include "FreeRTOS.h"
#include "task.h"

static void heartbeat(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    lcd_draw_string(12, 88, "Board check", LCD_FONT_32, LCD_WHITE, LCD_BLACK);
    lcd_draw_string(12, 136, "FreeRTOS running", LCD_FONT_24, LCD_CYAN, LCD_BLACK);
    for (;;) {
        HAL_GPIO_TogglePin(BOARD_LED_B_GPIO_Port, BOARD_LED_B_Pin);
        console_printf("heartbeat ms=%lu heap_free_B=%lu stack_min_words=%lu\r\n",
                       (unsigned long)xTaskGetTickCount(),
                       (unsigned long)xPortGetFreeHeapSize(),
                       (unsigned long)uxTaskGetStackHighWaterMark(NULL));
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(500));
    }
}

void start_application(void)
{
    if (xTaskCreate(heartbeat, "heartbeat", 512, NULL, 1, NULL) != pdPASS) {
        Error_Handler();
    }
}
