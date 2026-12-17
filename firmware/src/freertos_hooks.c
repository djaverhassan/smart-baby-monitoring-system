/*
 * freertos_hooks.c - FreeRTOS application hooks.
 */
#include "main.h"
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
    (void)name;
    Error_Handler();
}

void vApplicationMallocFailedHook(void)
{
    Error_Handler();
}
