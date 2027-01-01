#ifndef AOE2DC_AICA_REVERB_H
#define AOE2DC_AICA_REVERB_H

#include <stdint.h>

/* The echo of the music of a match: SOUNDCD asks LIBSD for mode 4 of the SPU2
 * (B628, 10790) and here the DSP of the AICA does the same work. */

#define AICA_REVERB_STEPS 128
#define AICA_REVERB_WORDS 32768 /* 16 bits each, the ring the DSP goes round */
#define AICA_REVERB_SEND 0xdu   /* 6 dB down; the output gives them back */

typedef struct {
    uint16_t program[AICA_REVERB_STEPS][4];
    int16_t coefficient[AICA_REVERB_STEPS]; /* 4096 is one */
    uint16_t address[64];
    int steps, output[2]; /* the steps whose coefficient is the depth */
} aica_reverb_t;

/* 0, or -1 when it does not fit. */
int aica_reverb_build(aica_reverb_t *out);
/* depth as in the SPU2, 0x7fff is all; the coefficient of both output steps. */
int aica_reverb_depth(unsigned depth);
/* Input of the DSP for a voice with that DIPAN: 0 centre, 1..7 left, 9..15 right. */
unsigned aica_reverb_input(unsigned dipan);

/* Dreamcast only. Without room the music goes on without echo. */
int aica_reverb_start(void);
void aica_reverb_stop(void);
void aica_reverb_set_depth(unsigned depth);
/* What a channel sends; dipan < 0 for nothing. */
void aica_reverb_channel(int channel, int dipan);

#endif
