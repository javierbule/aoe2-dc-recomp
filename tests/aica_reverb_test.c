/* The echo of the music in the DSP of the AICA against the one of the SPU2. */
#include <assert.h>
#include <stdio.h>
#include "aica_reverb_model.h"

/* 24 dB per octave from low to high, forwards. */
static double band(const double *x, int n, double rate, double low, double high) {
    double sum = 0.0, y1[2] = {0}, y2[2] = {0}, x1[2] = {0}, x2[2] = {0};
    const double centre = sqrt(low * high), w = 2.0 * M_PI * centre / rate;
    const double alpha = sin(w) * (high - low) / centre / 2.0;
    for(int i = 0; i < n; ++i) {
        double v = x[i];
        for(int k = 0; k < 2; ++k) {
            const double y = (alpha * (v - x2[k]) + 2.0 * cos(w) * y1[k] - (1.0 - alpha) * y2[k]) /
                             (1.0 + alpha);
            x2[k] = x1[k]; x1[k] = v; y2[k] = y1[k]; y1[k] = y;
            v = y;
        }
        sum += v * v;
    }
    return sum / rate;
}

static void both(const aica_reverb_t *program, double seconds, double *spu[2], double *dsp[2],
                 int side) {
    spu2_reverb_t *r = calloc(1, sizeof *r);
    aica_dsp_t *d = calloc(1, sizeof *d);
    for(int i = 0; i < (int)(seconds * 48000.0); ++i) {
        const double v = i == 0 ? 0.9 : 0.0, in[2] = {side != 1 ? v : 0.0, side != 0 ? v : 0.0};
        double out[2];
        spu2_reverb_step(r, in, out);
        spu[0][i] = out[0] * 48000.0;
        spu[1][i] = out[1] * 48000.0;
    }
    for(int i = 0; i < (int)(seconds * 44100.0); ++i) {
        /* the same push, and 15 is as quiet as the DSP goes on the other side */
        d->mixs[aica_reverb_input(side == 0 ? 0x1f : side == 1 ? 0x0f : 0)] =
            i == 0 ? (int32_t)(0.9 * 32767.0 * 16.0 * 0.5) : 0;
        aica_dsp_step(d, program);
        dsp[0][i] = d->output[0] / 16384.0 * 44100.0;
        dsp[1][i] = d->output[1] / 16384.0 * 44100.0;
    }
    assert(d->clipped == 0);
    free(r);
    free(d);
}

int main(void) {
    static aica_reverb_t program;
    static const double bands[6][2] = {{125, 250}, {250, 500}, {500, 1000}, {1000, 2000},
                                       {2000, 4000}, {4000, 8000}};
    double *spu[2], *dsp[2];
    int reads = 0, writes = 0;
    assert(aica_reverb_build(&program) == 0);
    for(int i = 0; i < program.steps; ++i) {
        const int access = (program.program[i][2] & 0x6000) != 0;
        assert(!access || (i & 1) != 0); /* the memory is only for the odd ones */
        reads += (program.program[i][2] & 0x2000) != 0;
        writes += (program.program[i][2] & 0x4000) != 0;
    }
    assert(reads == 16 && writes == 8);
    printf("%d steps, %d reads, %d writes\n", program.steps, reads, writes);
    assert(aica_reverb_depth(0) == 0 && aica_reverb_depth(0x2400) == 2304);
    assert(aica_reverb_depth(0x7fff) == 4095);
    assert(aica_reverb_input(0) == 0 && aica_reverb_input(0x11) == 1 && aica_reverb_input(0x1f) == 7);
    assert(aica_reverb_input(1) == 9 && aica_reverb_input(15) == 15);
    for(int s = 0; s < 2; ++s) {
        program.coefficient[program.output[s]] = 4095; /* as much as goes in: 6 dB less than all */
        spu[s] = calloc(48000 * 4, sizeof **spu);
        dsp[s] = calloc(48000 * 4, sizeof **dsp);
    }
    for(int side = 0; side < 3; ++side) {
        both(&program, 3.0, spu, dsp, side);
        for(int s = 0; s < 2; ++s) {
            printf("push %s, %s side:", side == 0 ? "left" : side == 1 ? "right" : "centre",
                   s == 0 ? "left" : "right");
            for(int b = 0; b < 6; ++b) {
                const double a = band(spu[s], 48000 * 3, 48000, bands[b][0], bands[b][1]);
                const double c = band(dsp[s], 44100 * 3, 44100, bands[b][0], bands[b][1]);
                const double db = 10.0 * log10(c / a);
                printf(" %+.1f", db);
                if(side == 2)
                    assert(fabs(db) < 2.0);
            }
            printf(" dB; what is left each 0.25 s:");
            for(int t = 0; t < 6; ++t) {
                const double a = band(spu[s] + t * 12000, 12000, 48000, 250, 4000);
                const double c = band(dsp[s] + t * 11025, 11025, 44100, 250, 4000);
                printf(" %.0f/%.0f", 10.0 * log10(a), 10.0 * log10(c));
                if(side == 2 && t < 4)
                    assert(fabs(10.0 * log10(c / a)) < 3.0);
            }
            puts("");
        }
    }
    puts("aica reverb test passed");
    return 0;
}
