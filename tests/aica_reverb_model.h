/* The echo of the SPU2 and the DSP of the AICA, both in plain C, to compare them. */
#ifndef AICA_REVERB_MODEL_H
#define AICA_REVERB_MODEL_H
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "aica_reverb.h"

/* SPU2, mode 4, at 48 kHz: halved with the 39 taps of the hardware, the unit at
 * 24 kHz and doubled again. */
typedef struct {
    double memory[0x40000];
    double in[2][64], out[2][64];
    unsigned base, clock;
} spu2_reverb_t;

static const int16_t spu2_fir[39] = {
    -1, 0, 2, 0, -10, 0, 35, 0, -103, 0, 266, 0, -616, 0, 1332, 0, -2960, 0, 10246, 16384,
    10246, 0, -2960, 0, 1332, 0, -616, 0, 266, 0, -103, 0, 35, 0, -10, 0, 2, 0, -1};

static double *spu2_at(spu2_reverb_t *r, int position) {
    return &r->memory[(r->base + (unsigned)position) & 0x3ffffu];
}

static double spu2_clamp(double v) { return v > 1.0 ? 1.0 : v < -1.0 ? -1.0 : v; }

static double spu2_filter(const double *ring, unsigned clock) {
    double sum = 0.0;
    for(unsigned i = 0; i < 39; ++i)
        sum += ring[(clock - i) & 63u] * spu2_fir[i] / 32768.0;
    return sum;
}

static void spu2_reverb_step(spu2_reverb_t *r, const double in[2], double out[2]) {
    static const int same[2] = {0xDFB, 0xB58}, diff[2] = {0x8D9, 0x5E9};
    static const int same_from[2] = {0xB59, 0x8DA}, diff_from[2] = {0x31D, 0x5EA};
    static const int comb[4][2] = {{0xD09, 0xA3C}, {0xBD9, 0x973}, {0x7EC, 0x4B0}, {0x6EF, 0x3D2}};
    static const double volume[4] = {0x4FA8 / 32768.0, -0x4320 / 32768.0, 0x4510 / 32768.0,
                                     -0x4110 / 32768.0};
    static const int apf[2][2] = {{0x31C, 0x238}, {0x154, 0xAA}}, back[2] = {0xE3, 0xA9};
    static const double g[2] = {0x5680 / 32768.0, 0x52C0 / 32768.0};
    const double iir = 0x6F60 / 32768.0, wall = -0x5980 / 32768.0;
    for(int s = 0; s < 2; ++s) {
        r->in[s][r->clock & 63u] = in[s];
        r->out[s][r->clock & 63u] = 0.0;
    }
    if((r->clock & 1u) == 0) {
        for(int s = 0; s < 2; ++s) {
            const double x = -spu2_filter(r->in[s], r->clock);
            for(int k = 0; k < 2; ++k) {
                const int to = 4 * (k == 0 ? same[s] : diff[s]);
                const int from = 4 * (k == 0 ? same_from[s] : diff_from[s]);
                const double before = *spu2_at(r, to - 1);
                *spu2_at(r, to) = spu2_clamp((x + *spu2_at(r, from) * wall - before) * iir + before);
            }
        }
        for(int s = 0; s < 2; ++s) {
            double v = 0.0;
            for(int i = 0; i < 4; ++i)
                v += *spu2_at(r, 4 * comb[i][s]) * volume[i];
            for(int i = 0; i < 2; ++i) {
                const double old = *spu2_at(r, 4 * (apf[i][s] - back[i]));
                v = spu2_clamp(v - g[i] * old);
                *spu2_at(r, 4 * apf[i][s]) = v;
                v = v * g[i] + old;
            }
            r->out[s][r->clock & 63u] = 2.0 * spu2_clamp(v);
        }
        ++r->base;
    }
    for(int s = 0; s < 2; ++s)
        out[s] = spu2_filter(r->out[s], r->clock);
    ++r->clock;
}

/* The DSP, step by step, as its documentation tells it. */
typedef struct {
    int32_t temp[128], mems[32], mixs[16];
    int16_t output[16];
    int32_t acc, value[4];
    uint32_t dec;
    int16_t ring[AICA_REVERB_WORDS];
    int clipped; /* times that a sum did not fit */
} aica_dsp_t;

static int32_t dsp_sign(int32_t v, int bits) { return (int32_t)((uint32_t)v << (32 - bits)) >> (32 - bits); }

static void aica_dsp_step(aica_dsp_t *d, const aica_reverb_t *p) {
    memset(d->output, 0, sizeof d->output);
    d->acc = 0;
    for(int s = 0; s < p->steps; ++s) {
        const uint16_t *op = p->program[s];
        const unsigned tra = op[0] >> 9 & 127, ira = op[1] >> 7 & 63, iwa = op[1] >> 1 & 31;
        const int32_t in = ira < 32 ? d->mems[ira] : ira < 48 ? dsp_sign(d->mixs[ira - 32], 20) * 16 : 0;
        const int32_t old = d->temp[(tra + d->dec) & 127];
        const int32_t b = op[2] & 2 ? 0 : op[2] & 1 ? d->acc : old;
        const int32_t x = op[1] >> 15 ? in : old;
        int32_t shifted = d->acc;
        if(shifted > 0x7fffff || shifted < -0x800000) {
            d->clipped++;
            shifted = shifted < 0 ? -0x800000 : 0x7fffff;
        }
        if(op[1] & 0x40)
            d->mems[iwa] = d->value[s & 3];
        d->acc = dsp_sign((int32_t)(((int64_t)x * p->coefficient[s]) >> 12) + b, 26);
        if(op[0] & 0x100)
            d->temp[((op[0] >> 1 & 127) + d->dec) & 127] = shifted;
        if((s & 1) != 0 && (op[2] & 0x6000) != 0) {
            int16_t *at = &d->ring[(p->address[op[3] >> 9 & 63] + d->dec) & (AICA_REVERB_WORDS - 1u)];
            if(op[2] & 0x2000)
                d->value[(s + 2) & 3] = *at * 256;
            if(op[2] & 0x4000)
                *at = (int16_t)(shifted >> 8);
        }
        if(op[2] & 0x1000)
            d->output[op[2] >> 8 & 15] = (int16_t)(d->output[op[2] >> 8 & 15] + (shifted >> 8));
    }
    --d->dec;
    memset(d->mixs, 0, sizeof d->mixs);
}
#endif
