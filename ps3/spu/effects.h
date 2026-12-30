/* Full-screen effects on the SPUs: what the PPU (src/effects.h) hands to spu/effects.c. */
#ifndef EFFECTS_H
#define EFFECTS_H
#include "../src/size.h"
enum { SPUS = 5, WIDEST = PICTURE_W > 1024 ? 1280 : 1024, OPS = 160, CHAINS = 64, LABEL_READY = 64, LABEL_DONE = 65 };
/* no test and nothing kept, with loops of their own: USUAL: no tint, the texture is a drawn picture with alpha; SOLID: no tint, alpha 128 all over; PLAIN: as USUAL with a tint */
enum { BLEND = 1, WHOLE = 2, ON_ALPHA = 4, WANT_ALPHA = 8, TINTED = 16, USUAL = 32, SOLID = 64, PLAIN = 128 };
enum { ALPHA_ADD = 1 }; /* (n + (n >> 8) + 1) >> 8 of n = alpha * 128 + this: a drawn picture's alpha as the PS2 counts it, like exact.fp */

/* where each pixel (or line) of the target reads the texture: two places and the weight of the second in sixteenths */
typedef struct { unsigned short a[WIDEST], b[WIDEST], w[WIDEST]; } Places;

/* one sprite; addresses are in main memory, colours in the order alpha, red, green, blue */
typedef struct {
    unsigned int to, toPitch, from, fromPitch, across, down, alphas; /* alphas: for each alpha of the texture, the drawn one * 256 + the one stored */
    int x0, x1, y0, y1;
    unsigned int flags;
    int source, under, factor; /* (texture * source + picture * under) * alpha + picture; alpha: 0 the drawn one, 1 the picture's, 2 fix */
    int fix;
    unsigned short tint[4];
    unsigned int keep; /* bits of the picture that stay */
    unsigned int unused[13];
} __attribute__((aligned(128))) Op; /* 128 bytes */

typedef struct { unsigned int seq, count, ops, ticks, worked; unsigned int unused[27]; } __attribute__((aligned(128))) Chain;
typedef struct { unsigned int passed, quit; unsigned int unused[30]; } __attribute__((aligned(128))) Gate;
typedef struct { unsigned int chains, gate, ready, done; unsigned int unused[28]; } __attribute__((aligned(128))) Setup;
#endif
