#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    CLIMATE = 1, LIGHT = 2, PROXIMITY = 4, MOTION = 8,
    ALL_READINGS = CLIMATE | LIGHT | PROXIMITY | MOTION
};

typedef struct {
    uint32_t ms;
    uint8_t valid;
    int16_t temp_dC;
    uint16_t humidity_dPct, lux, proximity;
    int16_t x_mg, y_mg, z_mg;
} Sample;

bool decode_aht21(Sample *s, const uint8_t frame[7]);
void decode_ap3216(Sample *s, const uint8_t frame[4]);
void decode_icm(Sample *s, const uint8_t frame[6]);

/* LEFT mutes the active alerts for this long. Alerts still active then ring again. */
#ifndef MUTE_MS
#define MUTE_MS 600000U
#endif

enum { TEMP_ALERT = 1, RH_ALERT = 2, TILT_ALERT = 4, CRY_ALERT = 8 };
typedef struct {
    Sample sample;
    uint32_t muted_at;
    uint8_t previous, active, acknowledged;
    bool received, stale;
} Monitor;

void monitor_accept(Monitor *m, const Sample *s);
void monitor_tick(Monitor *m, uint32_t now);
void monitor_ack(Monitor *m, uint32_t now);
void monitor_cry(Monitor *m, bool confirmed);
uint8_t monitor_missing(const Monitor *m);
