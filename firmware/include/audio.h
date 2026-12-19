#pragma once
#include "cry.h"

typedef enum {
    MIC_STARTING, MIC_OK, MIC_NO_SIGNAL, MIC_CLIPPING, MIC_INIT_FAULT, MIC_DMA_FAULT
} MicState;

typedef struct {
    CryResult result;
    MicState state;
    uint32_t ms, missed, worst_us;
} AudioStatus;

void audio_prepare(void);
void audio_create(void);
bool audio_receive(AudioStatus *status);
unsigned audio_stack_margin(void);
const char *audio_name(MicState state);
void audio_boundary(unsigned half);
void audio_error(void);

bool capture_setup(void);
bool capture_start(void);
bool capture_copy(unsigned half, int16_t *pcm);
