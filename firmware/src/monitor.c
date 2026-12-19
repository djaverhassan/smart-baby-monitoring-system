#include "monitor.h"

bool decode_aht21(Sample *s, const uint8_t frame[7])
{
    s->valid &= ~CLIMATE;
    if ((frame[0] & 0x88) != 0x08) return false;  /* busy or uncalibrated */
    uint8_t crc = 0xff;
    for (unsigned i = 0; i < 6; ++i) {
        crc ^= frame[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (uint8_t)((crc << 1) ^ ((crc & 0x80) ? 0x31 : 0));
        }
    }
    if (crc != frame[6]) return false;
    uint32_t rh = ((uint32_t)frame[1] << 12) | (frame[2] << 4) | (frame[3] >> 4);
    uint32_t t = ((uint32_t)(frame[3] & 15) << 16) | (frame[4] << 8) | frame[5];
    s->humidity_dPct = (uint16_t)((rh * 1000 + 524288) >> 20);
    s->temp_dC = (int16_t)((t * 2000 + 524288) >> 20) - 500;
    s->valid |= CLIMATE;
    return true;
}

void decode_ap3216(Sample *s, const uint8_t frame[4])
{
    /* Registers 0x0C..0x0F. Range 0, nominally 0.35 lux/count. */
    uint32_t counts = frame[0] | (frame[1] << 8);
    s->lux = (uint16_t)((35 * counts + 50) / 100);
    s->valid |= LIGHT;
    s->valid &= ~PROXIMITY;
    if (!((frame[2] | frame[3]) & 0x40)) {  /* IR overflow invalidates proximity only */
        s->proximity = ((frame[3] & 63) << 4) | (frame[2] & 15);
        s->valid |= PROXIMITY;
    }
}

static int16_t mg(const uint8_t *p)
{
    int16_t raw = (int16_t)((p[0] << 8) | p[1]);
    return (int16_t)((int32_t)raw * 1000 / 16384);  /* +/-2 g */
}

void decode_icm(Sample *s, const uint8_t frame[6])
{
    s->x_mg = mg(frame);
    s->y_mg = mg(frame + 2);
    s->z_mg = mg(frame + 4);
    s->valid |= MOTION;
}

void monitor_accept(Monitor *m, const Sample *s)
{
    m->received = true;
    m->stale = false;
    m->sample = *s;
    /* Classroom demonstration thresholds. Require two consecutive samples.
     * Each condition rearms independently after it clears. */
    uint8_t conditions = 0;
    if (s->valid & CLIMATE) {
        if (s->temp_dC < 150 || s->temp_dC > 350) conditions |= TEMP_ALERT;
        if (s->humidity_dPct < 250 || s->humidity_dPct > 800) conditions |= RH_ALERT;
    }
    if ((s->valid & MOTION) &&
        (s->x_mg > 500 || s->x_mg < -500 || s->y_mg > 500 || s->y_mg < -500)) {
        conditions |= TILT_ALERT;
    }
    m->active = (m->active & CRY_ALERT) | (conditions & m->previous);
    m->previous = conditions;
    m->acknowledged &= m->active;
}

void monitor_tick(Monitor *m, uint32_t now)
{
    if ((uint32_t)(now - m->sample.ms) > 3000U) {
        m->stale = true;
        m->sample.valid = 0;
        m->previous = 0;
        m->active &= CRY_ALERT;
        m->acknowledged &= m->active;
    }
}

void monitor_cry(Monitor *m, bool confirmed)
{
    if (confirmed) m->active |= CRY_ALERT;
    else m->active &= ~CRY_ALERT;
    m->acknowledged &= m->active;
}

void monitor_ack(Monitor *m)
{
    m->acknowledged = m->active;
}

uint8_t monitor_missing(const Monitor *m)
{
    return ALL_READINGS & ~m->sample.valid;
}
