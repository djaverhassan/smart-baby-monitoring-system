#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Tasks that must check in before the control task refreshes the watchdog.
 * The network task is not watched: it blocks for long periods by design and
 * local monitoring does not depend on it. */
typedef enum { WATCH_SENSORS, WATCH_AUDIO, WATCH_DISPLAY, WATCH_LOG, WATCH_COUNT } Watched;

/* Why the previous run ended. The fault values are fixed: the fault entry
 * points in stm32f4xx_it.c load them as literals. */
typedef enum {
    HEALTH_NONE, HEALTH_STALL, HEALTH_HARD_FAULT, HEALTH_MEM_FAULT, HEALTH_BUS_FAULT,
    HEALTH_USAGE_FAULT, HEALTH_STACK, HEALTH_HEAP, HEALTH_ASSERT, HEALTH_ERROR
} HealthReason;

/* Before the scheduler: print the reset cause and any saved record, then clear both. */
void health_boot(void);
/* Short LCD text after an abnormal restart, otherwise NULL. */
const char *health_notice(void);

/* Start the hardware watchdog. Call once from the task that feeds it. */
void health_start(void);
void health_checkin(Watched task);
/* Refresh the watchdog only while every watched task checked in recently.
 * After the first stall it saves the task name and stops refreshing. */
void health_feed(void);

/* Save why this run is ending. The first call in a run wins. */
void health_record(HealthReason reason, const char *name, uint32_t pc, uint32_t lr,
                   uint32_t a, uint32_t b);
/* Called from the fault entry points with the stacked exception frame. */
void health_fault(const uint32_t *frame, uint32_t reason) __attribute__((noreturn));
