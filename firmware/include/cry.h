#pragma once
#include <stdbool.h>
#include <stdint.h>

#define AUDIO_BLOCK 320
#define AUDIO_BLOCKS_PER_SECOND 50
#define FEATURE_COUNT 19

typedef struct {
    float sum[FEATURE_COUNT], squared[FEATURE_COUNT];
    uint16_t blocks, usable, peak, clipped;
} Features;

typedef struct {
    uint16_t score, peak, clipped, usable;
    bool detected, flat;
} CryResult;

typedef struct {
    uint8_t yes, no;
    bool confirmed;
} Confirmation;

/* Exactly one owner. Input is mono PCM16 at 16 kHz, one 20 ms block at a time. */
bool cry_push(Features *state, Confirmation *confirm, const int16_t *pcm, CryResult *out);
void cry_reset(Features *state, Confirmation *confirm);
bool cry_confirm(Confirmation *state, uint16_t score);
