/* Independent watchdog and a record of why the last run ended.
 *
 * The record occupies the top 64 bytes of the 64 KiB CCM RAM. Nothing else
 * uses CCM and the startup code does not initialize it, so the record survives
 * a reset but not a power cycle. A magic word and check word reject the
 * random contents found after power-up. */
#include "main.h"
#include "health.h"
#include "console.h"
#include "FreeRTOS.h"
#include "task.h"
#include <string.h>

#define RECORD_MAGIC 0x4d4f4e31u  /* "MON1" */
#define STALL_MS     3000u        /* longest normal gap between check-ins is about 1.6 s */

typedef struct {
    uint32_t magic, reason, pc, lr, a, b, check;
    char name[16];
} Record;

_Static_assert(sizeof(Record) <= 64, "reset record must fit the reserved CCM bytes");
static Record *const saved = (Record *)0x1000ffc0u;

static const char *const watched_names[WATCH_COUNT] = {"sensors", "audio", "lcd", "log"};
static volatile uint32_t seen[WATCH_COUNT];
static bool recorded, started, stalled, watchdog_reset;
static HealthReason previous;

static uint32_t check_word(const Record *r)
{
    return ~(r->magic ^ r->reason ^ r->pc ^ r->lr ^ r->a ^ r->b);
}

void health_record(HealthReason reason, const char *name, uint32_t pc, uint32_t lr,
                   uint32_t a, uint32_t b)
{
    if (recorded) return;
    recorded = true;
    Record r = {.magic = RECORD_MAGIC, .reason = reason, .pc = pc, .lr = lr, .a = a, .b = b};
    if (!name && xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) name = pcTaskGetName(NULL);
    if (name) strncpy(r.name, name, sizeof r.name - 1);
    r.check = check_word(&r);
    *saved = r;
    __DSB();
}

void health_fault(const uint32_t *frame, uint32_t reason)
{
    /* Frame: r0 r1 r2 r3 r12 lr pc xPSR. A nonzero IPSR field means the
     * fault came from an interrupt handler rather than a task. */
    health_record((HealthReason)reason, (frame[7] & 0x1ffu) ? "interrupt" : NULL,
                  frame[6], frame[5], SCB->CFSR, SCB->HFSR);
    Error_Handler();
}

void health_assert(const char *file, int line)
{
    __disable_irq();
    const char *base = file;
    for (const char *p = file; *p; ++p) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    health_record(HEALTH_ASSERT, base, 0, 0, (uint32_t)line, 0);
    Error_Handler();
}

static const char *reset_cause(void)
{
    /* PINRST accompanies every internal reset and BORRST accompanies power-on,
     * so test the specific flags first. */
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST)) return "watchdog";
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_WWDGRST)) return "window watchdog";
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_LPWRRST)) return "low power";
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_SFTRST)) return "software";
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_PORRST)) return "power on";
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_BORRST)) return "brownout";
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_PINRST)) return "reset pin";
    return "unknown";
}

void health_boot(void)
{
    const char *cause = reset_cause();
    bool power_on = __HAL_RCC_GET_FLAG(RCC_FLAG_PORRST);
    watchdog_reset = __HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST);
    __HAL_RCC_CLEAR_RESET_FLAGS();

    Record r = *saved;
    saved->magic = 0;
    if (power_on || r.magic != RECORD_MAGIC || r.check != check_word(&r) ||
        r.reason <= HEALTH_NONE || r.reason > HEALTH_ERROR) {
        console_printf("reset=%s\r\n", cause);
        return;
    }
    previous = (HealthReason)r.reason;
    r.name[sizeof r.name - 1] = '\0';
    for (char *c = r.name; *c; ++c) {
        if (*c < 32 || *c > 126) *c = '?';
    }
    static const char *const reasons[] = {
        "none", "stall", "HardFault", "MemManage", "BusFault", "UsageFault",
        "stack overflow", "heap exhausted", "assert", "error"
    };
    const char *task = r.name[0] ? r.name : "-";
    switch (previous) {
    case HEALTH_STALL:
        console_printf("reset=%s after=stall task=%s silent_ms=%lu\r\n",
                       cause, task, (unsigned long)r.a);
        break;
    case HEALTH_ASSERT:
        console_printf("reset=%s after=assert at=%s:%lu\r\n", cause, task, (unsigned long)r.a);
        break;
    case HEALTH_ERROR:
        console_printf("reset=%s after=error task=%s caller=0x%08lx\r\n",
                       cause, task, (unsigned long)r.pc);
        break;
    case HEALTH_STACK:
    case HEALTH_HEAP:
        console_printf("reset=%s after=%s task=%s\r\n", cause, reasons[previous], task);
        break;
    default:
        console_printf("reset=%s after=%s task=%s pc=0x%08lx lr=0x%08lx cfsr=0x%08lx hfsr=0x%08lx\r\n",
                       cause, reasons[previous], task, (unsigned long)r.pc,
                       (unsigned long)r.lr, (unsigned long)r.a, (unsigned long)r.b);
        break;
    }
}

const char *health_notice(void)
{
    if (previous == HEALTH_STALL) return "Restart: task hung";
    if (previous != HEALTH_NONE) return "Restart: fault";
    if (watchdog_reset) return "Watchdog restart";
    return NULL;
}

void health_start(void)
{
    uint32_t now = xTaskGetTickCount();
    for (unsigned i = 0; i < WATCH_COUNT; ++i) seen[i] = now;
    __HAL_DBGMCU_FREEZE_IWDG();  /* keep a halted debug session from resetting */
    IWDG->KR = 0xccccu;          /* start, which also starts the LSI oscillator */
    IWDG->KR = 0x5555u;          /* unlock the prescaler and reload registers */
    IWDG->PR = 3u;               /* LSI / 32, about 1 ms per count */
    IWDG->RLR = 2000u;           /* about 2 s; LSI tolerance gives 1.4 to 3.8 s */
    for (unsigned i = 0; IWDG->SR && i < 1000000u; ++i) {}
    IWDG->KR = 0xaaaau;
    started = true;
}

void health_checkin(Watched task)
{
    seen[task] = xTaskGetTickCount();
}

void health_feed(void)
{
    if (!started || stalled) return;
    uint32_t now = xTaskGetTickCount();
    for (unsigned i = 0; i < WATCH_COUNT; ++i) {
        /* Signed: a higher-priority task may check in after now was read. */
        int32_t silent = (int32_t)(now - seen[i]);
        if (silent > (int32_t)STALL_MS) {
            stalled = true;
            health_record(HEALTH_STALL, watched_names[i], 0, 0, (uint32_t)silent, 0);
            return;
        }
    }
    IWDG->KR = 0xaaaau;
}
