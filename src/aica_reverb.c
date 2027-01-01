#include "aica_reverb.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Mode 4 of the table of LIBSD at 0x4170: positions in units of 4 samples at
 * 24 kHz and volumes of 0x8000. */
enum { APF1 = 0xE3, APF2 = 0xA9 };
static const uint16_t mode_same[2] = {0x0DFB, 0x0B58}, mode_diff[2] = {0x08D9, 0x05E9};
static const uint16_t mode_same_from[2] = {0x0B59, 0x08DA}, mode_diff_from[2] = {0x031D, 0x05EA};
static const uint16_t mode_comb[4][2] = {
    {0x0D09, 0x0A3C}, {0x0BD9, 0x0973}, {0x07EC, 0x04B0}, {0x06EF, 0x03D2}};
static const int16_t mode_comb_volume[4] = {0x4FA8, -0x4320, 0x4510, -0x4110};
static const uint16_t mode_apf[2][2] = {{0x031C, 0x0238}, {0x0154, 0x00AA}};
static const int16_t mode_wall = -0x5980, mode_apf_volume[2] = {0x5680, 0x52C0};

/* The SPU2 works at 24 kHz and the DSP at 44.1: the same delays, and the two
 * filters that sound alike (the one of the halving and vIIR 0x6F60). */
#define RATE (44100.0 / 24000.0)
static const double iir = 0.775;

typedef struct {
    aica_reverb_t *out;
    int step, temp, reads, addresses;
    uint8_t memory[AICA_REVERB_STEPS]; /* steps with an access */
    struct { uint16_t at; int first, last; } read[32]; /* first and last step that uses it */
    int failed;
} build_t;

enum { X_TEMP, X_READ, X_INPUT };
enum { B_ZERO, B_ACC };

static unsigned place(unsigned position) {
    return AICA_REVERB_WORDS - 8u - (unsigned)(position * 4u * RATE + 0.5);
}

static int new_temp(build_t *b, int frames) {
    const int at = b->temp;
    b->temp += frames;
    b->failed |= b->temp > 128;
    return at;
}

/* ACC = X * k + (0 or ACC) */
static void step(build_t *b, int kind, int x, double k, int add) {
    uint16_t *op = b->out->program[b->step];
    int value = (int)lrint(k * 4096.0);
    if(b->step >= AICA_REVERB_STEPS - 4) {
        b->failed = 1;
        return;
    }
    b->out->coefficient[b->step] = (int16_t)(value > 4095 ? 4095 : value < -4096 ? -4096 : value);
    op[1] |= 1u << 13; /* YSEL: the coefficient */
    if(kind == X_TEMP)
        op[0] |= (uint16_t)(x << 9);
    else {
        op[1] |= 1u << 15; /* XSEL: MEMS or MIXS */
        op[1] |= (uint16_t)((kind == X_INPUT ? 0x20 + x : x) << 7);
        if(kind == X_READ) {
            if(b->read[x].first < 0)
                b->read[x].first = b->step;
            b->read[x].last = b->step;
        }
    }
    op[2] |= add == B_ACC ? 1u : 2u;
    ++b->step;
}

/* What the step before gave goes to TEMP. */
static void keep(build_t *b, int temp) {
    b->out->program[b->step][0] |= (uint16_t)(1u << 8 | temp << 1);
}

/* A step that does nothing, but does not lose ACC. */
static void idle(build_t *b) {
    b->out->program[b->step][1] |= 1u << 13;
    b->out->program[b->step][2] |= 1u;
    ++b->step;
}

/* The next write needs an odd step after the last of its sum. */
static void align(build_t *b, int sum) {
    if(((b->step + sum) & 1) == 0)
        idle(b);
}

static void store(build_t *b, unsigned position) {
    uint16_t *op = b->out->program[b->step];
    b->failed |= (b->step & 1) == 0 || b->memory[b->step] || b->addresses >= 64;
    if(b->failed)
        return;
    b->memory[b->step] = 1;
    b->out->address[b->addresses] = (uint16_t)place(position);
    op[2] |= 1u << 14;
    op[3] |= (uint16_t)(1u << 15 | b->addresses++ << 9); /* as whole 16 bits */
}

static int load(build_t *b, unsigned position) {
    b->read[b->reads].at = (uint16_t)place(position);
    b->read[b->reads].first = -1;
    return b->reads++;
}

/* The reads go wherever there is room; one that comes after its use serves the
 * next sample, with one less of delay. */
static void place_reads(build_t *b) {
    for(int i = 0; i < b->reads; ++i) {
        int at = 1; /* it arrives two steps later, and not between two uses */
        while(at < AICA_REVERB_STEPS - 4 &&
              (b->memory[at] || (at + 2 >= b->read[i].first && at + 2 <= b->read[i].last)))
            at += 2;
        if(at >= AICA_REVERB_STEPS - 4 || b->addresses >= 64) {
            b->failed = 1;
            return;
        }
        b->memory[at] = 1;
        b->out->address[b->addresses] =
            (uint16_t)(b->read[i].at - (at + 2 >= b->read[i].first ? 1 : 0));
        b->out->program[at][2] |= 1u << 13;
        b->out->program[at][3] |= (uint16_t)(1u << 15 | b->addresses++ << 9);
        b->out->program[at + 2][1] |= (uint16_t)(1u << 6 | i << 1);
        if(at + 3 > b->step)
            b->step = at + 3;
    }
}

int aica_reverb_build(aica_reverb_t *out) {
    build_t b = {.out = out};
    int input[2], same[2], diff[2], from[2][2], comb[2][4], apf[2][2];
    memset(out, 0, sizeof(*out));
    for(int side = 0; side < 2; ++side) {
        input[side] = new_temp(&b, 4);
        same[side] = new_temp(&b, 3);
        diff[side] = new_temp(&b, 3);
        from[0][side] = load(&b, mode_same_from[side]);
        from[1][side] = load(&b, mode_diff_from[side]);
        for(int i = 0; i < 4; ++i)
            comb[side][i] = load(&b, mode_comb[i][side]);
        for(int i = 0; i < 2; ++i)
            apf[side][i] = load(&b, mode_apf[i][side] - (i == 0 ? APF1 : APF2));
    }
    for(int side = 0; side < 2; ++side) {
        for(int i = 0, any = B_ZERO; i < 16; ++i) {
            const int quiet = side == 0 ? i >= 9 : i >= 1 && i <= 7;
            if(i == 8)
                continue;
            step(&b, X_INPUT, i, quiet ? pow(10.0, -0.15 * (i & 7)) : 0.99999, any);
            any = B_ACC;
        }
        keep(&b, input[side]);
        for(int k = 0; k < 2; ++k) { /* vLIN and vRIN are -1 */
            const int state = k == 0 ? same[side] : diff[side];
            idle(&b);
            align(&b, 5);
            step(&b, X_TEMP, input[side], -0.21 * iir, B_ZERO);
            step(&b, X_TEMP, input[side] + 1, -0.58 * iir, B_ACC);
            step(&b, X_TEMP, input[side] + 2, -0.21 * iir, B_ACC);
            step(&b, X_TEMP, state + 1, 1.0 - iir, B_ACC);
            step(&b, X_READ, from[k][side], mode_wall / 32768.0 * iir, B_ACC);
            keep(&b, state);
            store(&b, k == 0 ? mode_same[side] : mode_diff[side]);
        }
    }
    for(int side = 0; side < 2; ++side) {
        int value = -1;
        for(int i = 0; i < 2; ++i) {
            const double g = mode_apf_volume[i] / 32768.0;
            align(&b, i == 0 ? 5 : 3);
            if(i == 0)
                for(int k = 0; k < 4; ++k)
                    step(&b, X_READ, comb[side][k], mode_comb_volume[k] / 32768.0,
                         k == 0 ? B_ZERO : B_ACC);
            else { /* out = v * g + old */
                const double before = mode_apf_volume[0] / 32768.0;
                step(&b, X_READ, apf[side][0], 0.99999, B_ZERO);
                step(&b, X_TEMP, value, before, B_ACC);
            }
            step(&b, X_READ, apf[side][i], -g, B_ACC);
            value = new_temp(&b, 1);
            keep(&b, value);
            store(&b, mode_apf[i][side]);
            idle(&b);
        }
        {
            const int last = new_temp(&b, 1);
            step(&b, X_READ, apf[side][1], 0.99999, B_ZERO);
            step(&b, X_TEMP, value, mode_apf_volume[1] / 32768.0, B_ACC);
            keep(&b, last);
            idle(&b);
            out->output[side] = b.step;
            step(&b, X_TEMP, last, 0.0, B_ZERO);
            out->program[b.step][2] |= (uint16_t)(1u << 12 | side << 8); /* EFREG */
            idle(&b);
        }
    }
    place_reads(&b);
    out->steps = b.step;
    if(b.failed)
        fprintf(stderr, "aica_reverb: the program does not fit\n");
    return b.failed ? -1 : 0;
}

int aica_reverb_depth(unsigned depth) {
    const int value = (int)((depth > 0x7fffu ? 0x7fffu : depth) * 2u >> 3);
    return value > 4095 ? 4095 : value;
}

unsigned aica_reverb_input(unsigned dipan) {
    const unsigned steps = (dipan & 15u) > 7u ? 7u : dipan & 15u;
    return steps == 0 ? 0 : (dipan & 16u) != 0 ? steps : 8u + steps;
}

#ifdef _arch_dreamcast
#include <dc/g2bus.h>
#include <dc/sound/sound.h>
#include <dc/spu.h>

#define AICA_REG(x) (0xa0700000u + (uint32_t)(x))

static uint32_t ring;
static int output[2];
static unsigned current;

/* The queue of the G2 has room for 8 writes. */
static void put(uint32_t address, uint32_t value) {
    static unsigned written;
    if((written++ & 7u) == 0)
        g2_fifo_wait();
    g2_write_32(address, value);
}

int aica_reverb_start(void) {
    static aica_reverb_t reverb;
    if(ring != 0)
        return 0;
    if(aica_reverb_build(&reverb) < 0)
        return -1;
    ring = snd_mem_malloc(AICA_REVERB_WORDS * 2u + 2048u); /* RBP counts in 2 KB */
    if(ring == 0) {
        fprintf(stderr, "aica_reverb: no sound memory for the echo\n");
        return -1;
    }
    aica_reverb_channel(-1, -1);
    for(int i = 0; i < AICA_REVERB_STEPS; ++i)
        for(int k = 0; k < 4; ++k)
            put(AICA_REG(0x3400 + i * 16 + k * 4), 0);
    for(int i = 0; i < 128 * 2; ++i)
        put(AICA_REG(0x4000 + i * 4), 0); /* TEMP */
    for(int i = 0; i < 32 * 2; ++i)
        put(AICA_REG(0x4400 + i * 4), 0); /* MEMS */
    spu_memset_sq(ring, 0, AICA_REVERB_WORDS * 2u + 2048u);
    put(AICA_REG(0x2804), 2u << 13 | (((ring + 2047u) >> 11) & 0xfffu));
    for(int i = 0; i < AICA_REVERB_STEPS; ++i)
        put(AICA_REG(0x3000 + i * 4), (uint32_t)(uint16_t)(reverb.coefficient[i] * 8));
    for(int i = 0; i < 64; ++i)
        put(AICA_REG(0x3200 + i * 4), reverb.address[i]);
    for(int i = 0; i < reverb.steps; ++i)
        for(int k = 0; k < 4; ++k)
            put(AICA_REG(0x3400 + i * 16 + k * 4), reverb.program[i][k]);
    put(AICA_REG(0x2000), 0x0f1fu); /* EFSDL and EFPAN: left */
    put(AICA_REG(0x2004), 0x0f0fu); /* right */
    output[0] = reverb.output[0];
    output[1] = reverb.output[1];
    current = 0;
    return 0;
}

void aica_reverb_stop(void) {
    if(ring == 0)
        return;
    put(AICA_REG(0x2000), 0);
    put(AICA_REG(0x2004), 0);
    for(int i = 0; i < AICA_REVERB_STEPS; ++i) /* nobody writes in the ring now */
        for(int k = 3; k >= 0; --k)
            put(AICA_REG(0x3400 + i * 16 + k * 4), 0);
    aica_reverb_channel(-1, -1);
    snd_mem_free(ring);
    ring = 0;
}

void aica_reverb_set_depth(unsigned depth) {
    if(ring == 0 || depth == current)
        return;
    current = depth;
    for(int i = 0; i < 2; ++i)
        put(AICA_REG(0x3000 + output[i] * 4), (uint32_t)aica_reverb_depth(depth) << 3);
}

void aica_reverb_channel(int channel, int dipan) {
    const uint32_t value = ring == 0 || dipan < 0 ? 0
        : AICA_REVERB_SEND << 4 | aica_reverb_input((unsigned)dipan);
    for(int i = channel < 0 ? 0 : channel; i < 64 && (channel < 0 || i == channel); ++i)
        put(AICA_REG(i * 0x80 + 0x20), value);
}
#endif
