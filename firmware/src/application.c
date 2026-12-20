#include "main.h"
#include "display.h"
#include "sensors.h"
#include "console.h"
#include "health.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

static QueueHandle_t samples, screens, logs;
static TaskHandle_t sense_handle, control_handle, display_handle;

static void sense_task(void *arg)
{
    (void)arg;
    TickType_t next = xTaskGetTickCount();
    for (;;) {
        health_checkin(WATCH_SENSORS);
        Sample s;
        sensors_read(&s);
        xQueueOverwrite(samples, &s);
        vTaskDelayUntil(&next, pdMS_TO_TICKS(1000));
    }
}

/* Three equal 20 ms polls per transition. A held key generates one action. */
typedef struct { bool down; unsigned count; } Button;

static bool pressed(Button *key, uint16_t pin)
{
    bool low = HAL_GPIO_ReadPin(GPIOC, pin) == GPIO_PIN_RESET;
    if (low == key->down) key->count = 0;
    else if (++key->count == 3) {
        key->count = 0;
        key->down = low;
        return low;
    }
    return false;
}

static void control_task(void *arg)
{
    (void)arg;
    Snapshot view = {.restarted = health_notice() != NULL};
    Monitor *m = &view.monitor;
    Button left = {0}, right = {0};
    TickType_t next = xTaskGetTickCount();
    uint32_t beep_start = 0, test_start = 0;
    bool initial = true;
    health_start();
    for (;;) {
        uint32_t now = xTaskGetTickCount();
        uint32_t late = now - next;
        if (late > view.worst_late_ms) view.worst_late_ms = late;
        uint8_t was_ringing = m->active & ~m->acknowledged;
        bool was_stale = m->stale;
        bool was_testing = view.testing;
        Sample s;
        bool fresh = xQueueReceive(samples, &s, 0) == pdPASS;
        if (fresh) {
            if (m->received) view.period_ms = s.ms - m->sample.ms;
            monitor_accept(m, &s);
        }
        monitor_tick(m, now);
        bool audio_changed = audio_receive(&view.audio);
        bool network_changed = network_receive(&view.network);
        now = xTaskGetTickCount();
        if (now - view.audio.ms > 2500 && view.audio.state != MIC_DMA_FAULT) {
            view.audio.state = MIC_DMA_FAULT;
            audio_changed = true;
        }
        monitor_cry(m, view.audio.state == MIC_OK && view.audio.result.detected);
        if (view.testing && now - test_start >= 2000) view.testing = false;
        if (pressed(&right, KEY_TEST)) {
            view.testing = true;
            test_start = now;
        }
        bool ack = pressed(&left, KEY_ACK);
        if (ack) {
            view.testing = false;
            view.restarted = false;
            monitor_ack(m, now);
        }
        uint8_t ringing = m->active & ~m->acknowledged;
        if ((ringing & ~was_ringing) || (view.testing && !was_testing)) beep_start = now;
        /* 120 ms pulse, repeated every 5 seconds until acknowledged. */
        buzzer_set((view.testing || ringing) && (now - beep_start) % 5000 < 120);
        bool fault = m->stale || (m->received && monitor_missing(m)) || view.audio.state > MIC_OK;
        bool red = view.testing || m->active || (fault && now % 500 < 250);
        HAL_GPIO_WritePin(GPIOF, BOARD_LED_R_Pin, red ? GPIO_PIN_RESET : GPIO_PIN_SET);
        HAL_GPIO_WritePin(GPIOF, BOARD_LED_B_Pin, now % 1000 < 100 ? GPIO_PIN_RESET : GPIO_PIN_SET);
        if (initial || fresh || audio_changed || network_changed || ack ||
            ringing != was_ringing || was_testing != view.testing || was_stale != m->stale) {
            initial = false;
            xQueueOverwrite(screens, &view);
            if (xQueueSend(logs, &view, 0) != pdPASS) ++view.log_drops;
        }
        health_feed();
        vTaskDelayUntil(&next, pdMS_TO_TICKS(20));
    }
}

static void display_task(void *arg)
{
    (void)arg;
    display_init();
    for (;;) {
        Snapshot view;
        health_checkin(WATCH_DISPLAY);
        if (xQueueReceive(screens, &view, pdMS_TO_TICKS(1000)) == pdPASS) display_update(&view);
    }
}

static void logger_task(void *arg)
{
    (void)arg;
    uint32_t last_stats = 0;
    for (;;) {
        Snapshot v;
        health_checkin(WATCH_LOG);
        if (xQueueReceive(logs, &v, pdMS_TO_TICKS(1000)) != pdPASS) continue;
        const Monitor *m = &v.monitor;
        const Sample *s = &m->sample;
        console_printf("ms=%lu sample_ms=%lu dt=%lu valid=%02x stale=%u alarm=%02x ack=%02x test=%u drops=%lu\r\n",
                       (unsigned long)xTaskGetTickCount(), (unsigned long)s->ms,
                       (unsigned long)v.period_ms, (unsigned)s->valid, (unsigned)m->stale,
                       (unsigned)m->active, (unsigned)m->acknowledged, (unsigned)v.testing,
                       (unsigned long)v.log_drops);
        const AudioStatus *a = &v.audio;
        console_printf("mic=%s audio_ms=%lu score_pm=%u peak=%u clips=%u blocks=%u missed=%lu worst_us=%lu stack_words=%u\r\n",
                       audio_name(a->state), (unsigned long)a->ms, (unsigned)a->result.score,
                       (unsigned)a->result.peak, (unsigned)a->result.clipped,
                       (unsigned)a->result.usable, (unsigned long)a->missed,
                       (unsigned long)a->worst_us, audio_stack_margin());
        if (m->received && !m->stale) {
            if (s->valid & CLIMATE) console_printf("temp_dC=%d rh_dPct=%u\r\n", s->temp_dC, (unsigned)s->humidity_dPct);
            else console_write("AHT21 unavailable\r\n");
            if (s->valid & LIGHT) console_printf("lux=%u\r\n", (unsigned)s->lux);
            else console_write("AP3216C unavailable\r\n");
            if (s->valid & PROXIMITY) console_printf("proximity=%u\r\n", (unsigned)s->proximity);
            else console_write("proximity unavailable\r\n");
            if (s->valid & MOTION) console_printf("accel_mg=%d,%d,%d\r\n", s->x_mg, s->y_mg, s->z_mg);
            else console_write("ICM20608 unavailable\r\n");
        }
        if (s->ms - last_stats >= 5000) {
            last_stats = s->ms;
            console_printf("heap_min_B=%lu stack_min_words(sense,ctrl,lcd,log)=%lu,%lu,%lu,%lu ctrl_max_late_ms=%lu\r\n",
                           (unsigned long)xPortGetMinimumEverFreeHeapSize(),
                           (unsigned long)uxTaskGetStackHighWaterMark(sense_handle),
                           (unsigned long)uxTaskGetStackHighWaterMark(control_handle),
                           (unsigned long)uxTaskGetStackHighWaterMark(display_handle),
                           (unsigned long)uxTaskGetStackHighWaterMark(NULL),
                           (unsigned long)v.worst_late_ms);
        }
    }
}

void start_application(void)
{
    MX_I2C2_Init();
    aht_init();
    buzzer_init();
    audio_prepare();
    console_write("Room monitor | LEFT mute | RIGHT test | PCM16 16 kHz, local inference\r\n");
    audio_create();
    network_create();
    samples = xQueueCreate(1, sizeof(Sample));
    screens = xQueueCreate(1, sizeof(Snapshot));
    logs = xQueueCreate(8, sizeof(Snapshot));
    if (!samples || !screens || !logs ||
        xTaskCreate(sense_task, "sensors", 512, NULL, 2, &sense_handle) != pdPASS ||
        xTaskCreate(control_task, "control", 384, NULL, 3, &control_handle) != pdPASS ||
        xTaskCreate(display_task, "lcd", 640, NULL, 1, &display_handle) != pdPASS ||
        xTaskCreate(logger_task, "log", 640, NULL, 1, NULL) != pdPASS) {
        Error_Handler();
    }
}
