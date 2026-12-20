#include "main.h"
#include "audio.h"
#include "health.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

static bool prepared;
static volatile bool dma_error;
static TaskHandle_t worker;
static QueueHandle_t reports;
static uint32_t sequence;
static int16_t mono[AUDIO_BLOCK];

void audio_prepare(void)
{
    /* The sensor task takes exclusive ownership of I2C2 after this probe. */
    prepared = capture_setup();
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void audio_boundary(unsigned half)
{
    BaseType_t wake = pdFALSE;
    /* Low bit selects the completed half. The counter reveals lost notifications. */
    ++sequence;
    xTaskNotifyFromISR(worker, (sequence << 1) | half, eSetValueWithOverwrite, &wake);
    portYIELD_FROM_ISR(wake);
}

void audio_error(void)
{
    dma_error = true;
}

static void publish(AudioStatus *report, MicState state)
{
    report->state = state;
    report->ms = xTaskGetTickCount();
    if (state != MIC_OK) report->result.detected = false;
    xQueueOverwrite(reports, report);
}

static void process_audio(void *unused)
{
    (void)unused;
    AudioStatus report = {0};
    Features features = {0};
    Confirmation confirm = {0};
    uint32_t last = 0;
    if (!prepared || !capture_start()) dma_error = true;
    for (;;) {
        health_checkin(WATCH_AUDIO);
        if (dma_error) {
            publish(&report, prepared ? MIC_DMA_FAULT : MIC_INIT_FAULT);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        uint32_t event;
        if (xTaskNotifyWait(0, UINT32_MAX, &event, pdMS_TO_TICKS(250)) != pdTRUE) {
            cry_reset(&features, &confirm);
            publish(&report, MIC_DMA_FAULT);
            continue;
        }
        uint32_t start = DWT->CYCCNT;
        uint32_t current = event >> 1;
        uint32_t lost = (current - last - 1) & 0x7fffffffU;
        last = current;
        bool copied = capture_copy(event & 1U, mono);
        if (lost || !copied) {
            report.missed += lost + !copied;
            cry_reset(&features, &confirm);
            publish(&report, MIC_DMA_FAULT);
            if (!copied) continue;
        }
        bool complete = cry_push(&features, &confirm, mono, &report.result);
        uint32_t usec = (DWT->CYCCNT - start) / (SystemCoreClock / 1000000U);
        if (usec > report.worst_us) report.worst_us = usec;
        if (complete) {
            MicState state = report.result.flat ? MIC_NO_SIGNAL :
                             report.result.clipped > 160 ? MIC_CLIPPING : MIC_OK;
            if (state != MIC_OK) cry_reset(&features, &confirm);
            publish(&report, state);
        }
    }
}

void audio_create(void)
{
    reports = xQueueCreate(1, sizeof(AudioStatus));
    if (!reports || xTaskCreate(process_audio, "audio", 1024, NULL, 4, &worker) != pdPASS) {
        Error_Handler();
    }
}

bool audio_receive(AudioStatus *status)
{
    return xQueueReceive(reports, status, 0) == pdPASS;
}

unsigned audio_stack_margin(void)
{
    return uxTaskGetStackHighWaterMark(worker);
}

const char *audio_name(MicState state)
{
    static const char *const names[] = {"Starting", "Ready", "No signal", "Clipping",
                                        "Init fault", "DMA fault"};
    return names[state];
}
