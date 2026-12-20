/*
 * freertos_hooks.c - FreeRTOS application hooks.
 */
#include "main.h"
#include "health.h"
#include "FreeRTOS.h"
#include "task.h"

/* Idle waits for the next interrupt. The SysTick continues in sleep. */
void vApplicationIdleHook(void)
{
    HAL_PWR_EnterSLEEPMode(PWR_MAINREGULATOR_ON, PWR_SLEEPENTRY_WFI);
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    health_record(HEALTH_STACK, name, 0, 0, 0, 0);
    Error_Handler();
}

void vApplicationMallocFailedHook(void)
{
    health_record(HEALTH_HEAP, NULL, 0, 0, 0, 0);
    Error_Handler();
}
