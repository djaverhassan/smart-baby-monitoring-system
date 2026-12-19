#include "cry.h"
#include "cry_model.h"
#include <math.h>
#include <string.h>

/* The audio task alone owns the FFT workspace. RAM cost is fixed at 2 KiB. */
static float re[256], im[256];

static void transform(void)
{
    unsigned j = 0;
    for (unsigned i = 1; i < 256; ++i) {
        unsigned bit = 128;
        while (j & bit) {
            j ^= bit;
            bit >>= 1;
        }
        j |= bit;
        if (i < j) {
            float tmp = re[i];
            re[i] = re[j];
            re[j] = tmp;
        }
    }
    for (unsigned n = 2; n <= 256; n *= 2) {
        unsigned step = 256 / n;
        for (unsigned base = 0; base < 256; base += n) {
            for (unsigned k = 0; k < n / 2; ++k) {
                unsigned a = base + k, b = a + n / 2;
                float c = sine[k * step + 64], s = sine[k * step];
                float r = c * re[b] + s * im[b], v = c * im[b] - s * re[b];
                re[b] = re[a] - r;
                im[b] = im[a] - v;
                re[a] += r;
                im[a] += v;
            }
        }
    }
}

static void accumulate(Features *state, unsigned i, float value)
{
    state->sum[i] += value;
    state->squared[i] += value * value;
}

static void analyse(Features *state, const int16_t *pcm)
{
    int32_t sum = 0;
    for (unsigned i = 0; i < 256; ++i) sum += pcm[i];
    float mean = sum / 256.0f;
    unsigned crossings = 0;
    float energy = 0;
    for (unsigned i = 0; i < AUDIO_BLOCK; ++i) {
        float centered = pcm[i] - mean;
        if (fabsf(centered) > state->peak) state->peak = (uint16_t)fabsf(centered);
        if (pcm[i] >= 32752 || pcm[i] <= -32752) ++state->clipped;
        if (i >= 256) continue;
        if (i && (pcm[i-1] >= mean) != (centered >= 0)) ++crossings;
        energy += centered * centered;
        re[i] = centered * hann[i];
        im[i] = 0;
    }
    if (energy < 256 * 16 * 16) return;
    ++state->usable;
    transform();
    float total = 0, strongest = 0;
    for (unsigned i = 2; i < 128; ++i) {
        float p = re[i]*re[i] + im[i]*im[i];
        re[i] = p;
        total += p;
        if (p > strongest) strongest = p;
    }
    if (total < 1) total = 1;
    for (unsigned b = 0; b + 1 < sizeof bands; ++b) {
        float p = 0;
        for (unsigned i = bands[b]; i < bands[b+1]; ++i) p += re[i];
        accumulate(state, b, p / total);
    }
    accumulate(state, FEATURE_COUNT - 2, strongest / total);
    accumulate(state, FEATURE_COUNT - 1, crossings / 255.0f);
}

static uint16_t infer(const Features *state)
{
    if (state->usable < 10) return 0;
    uint16_t x[FEATURE_COUNT * 2];
    for (unsigned i = 0; i < FEATURE_COUNT; ++i) {
        float mean = state->sum[i] / state->usable;
        float var = state->squared[i] / state->usable - mean * mean;
        x[i] = (uint16_t)(mean * 10000 + 0.5f);
        x[i + FEATURE_COUNT] = (uint16_t)(sqrtf(var > 0 ? var : 0) * 10000 + 0.5f);
    }
    unsigned total = 0;
    const unsigned trees = sizeof roots / sizeof roots[0];
    for (unsigned tree = 0; tree < trees; ++tree) {
        unsigned i = roots[tree];
        while (forest[i].feature != 255) {
            i = x[forest[i].feature] <= forest[i].limit ? i + 1 : forest[i].right;
        }
        total += forest[i].limit;
    }
    return (uint16_t)(total / trees);
}

bool cry_confirm(Confirmation *state, uint16_t score)
{
    if (score >= CRY_LIMIT) {
        state->no = 0;
        if (state->yes < 2) ++state->yes;
        if (state->yes == 2) state->confirmed = true;
    } else {
        state->yes = 0;
        if (state->no < 2) ++state->no;
        if (state->no == 2) state->confirmed = false;
    }
    return state->confirmed;
}

bool cry_push(Features *state, Confirmation *confirm, const int16_t *pcm, CryResult *out)
{
    analyse(state, pcm);
    if (++state->blocks < AUDIO_BLOCKS_PER_SECOND) return false;
    out->score = infer(state);
    out->peak = state->peak;
    out->clipped = state->clipped;
    out->usable = state->usable;
    out->flat = state->peak == 0;
    if (out->flat) *confirm = (Confirmation){0};
    out->detected = cry_confirm(confirm, out->score);
    *state = (Features){0};
    return true;
}

void cry_reset(Features *state, Confirmation *confirm)
{
    *state = (Features){0};
    *confirm = (Confirmation){0};
}
