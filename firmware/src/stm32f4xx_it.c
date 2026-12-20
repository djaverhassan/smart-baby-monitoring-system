/*
 * stm32f4xx_it.c - Interrupt handlers.
 *
 * SVC_Handler and PendSV_Handler come from the FreeRTOS port (mapped in
 * FreeRTOSConfig.h).
 */
#include "main.h"
#include "stm32f4xx_it.h"
#include "health.h"
#include "FreeRTOS.h"
#include "task.h"

extern void xPortSysTickHandler(void);

/* Pass the stacked exception frame (MSP or PSP, from EXC_RETURN bit 2) and
 * the reason to health_fault, which saves the faulting PC for the next boot. */
#define FAULT_ENTRY(handler, reason)              \
    __attribute__((naked)) void handler(void)     \
    {                                             \
        __asm volatile("tst lr, #4\n"             \
                       "ite eq\n"                 \
                       "mrseq r0, msp\n"          \
                       "mrsne r0, psp\n"          \
                       "movs r1, #" #reason "\n"  \
                       "b health_fault\n");       \
    }

_Static_assert(HEALTH_HARD_FAULT == 2 && HEALTH_MEM_FAULT == 3 &&
               HEALTH_BUS_FAULT == 4 && HEALTH_USAGE_FAULT == 5,
               "fault entry literals must match HealthReason");
FAULT_ENTRY(HardFault_Handler, 2)
FAULT_ENTRY(MemManage_Handler, 3)
FAULT_ENTRY(BusFault_Handler, 4)
FAULT_ENTRY(UsageFault_Handler, 5)

void NMI_Handler(void)        { for (;;) {} }
void DebugMon_Handler(void)   {}

/* 1 kHz SysTick shared by the HAL time base (HAL_Delay, HAL timeouts) and
 * the FreeRTOS tick. FreeRTOS keeps the same 1 kHz rate when it starts. */
void SysTick_Handler(void)
{
    HAL_IncTick();
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        xPortSysTickHandler();
    }
}
