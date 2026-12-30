/* Where dust and Ico's shadow change something: what the PPU (sprinkle() and shadowParts() in src/gs.c) hands to spu/strips.c, and the search for dust. After src/size.h. */
#ifndef STRIPS_H
#define STRIPS_H
#include <math.h>
enum { PARTS = 64, STRIPS = 12, SPRITES = 256, SLOTS = 24, DRAW = 10, CUT = 3 }; /* DRAW, CUT: the commands of a draw and of a scissor */
enum { JUMP = 0x20000000, CALL = 2, RETURN = 0x20000, LABEL_SHADOW = 66, SHADOW_BYTES = (256 * 256 + 128 * 128 + 64 * 64) * 4 }; /* the RSX's, with a place in its commands */

typedef struct { float x, y, z, u, v, q; unsigned char color[4]; unsigned int none; } __attribute__((aligned(8))) Vertex; /* 32 bytes, see add() */
/* pictures: 0 for dust, else where main memory gets Shadow.c's three, 256, 128 and 64 wide and high, as soon as *label is number; repeats: at their edges
 * follows: right after the last job's dust, in the same part of the screen */
typedef struct { int first, count, w, h, edge[2][3], scissor[4]; unsigned int pictures, label, number, repeats, follows; } __attribute__((aligned(128))) Job;
typedef struct {
    Job job;
    unsigned char peaks[PARTS][PARTS];
    Vertex corners[4 * SPRITES];
    unsigned int cover[(SPRITES * DRAW + 32 + 31) & ~31], draws[(SPRITES * STRIPS * (DRAW + CUT) + 32 + 31) & ~31]; /* commands, ending with RETURN */
    unsigned int list, unused[31];
} __attribute__((aligned(128))) Slot;
typedef struct { unsigned int posted, quit, slots; unsigned int unused[29]; } __attribute__((aligned(128))) StripsGate;

/* Finds where a sprite's alpha can be more than 0: in up to STRIPS strips across the screen, from the highest alpha of each part of the texture.
 * edge: across, down: does the texture repeat, else its first and last texel. */
typedef struct { short left, top, right, bottom; } Strip;

static inline int part(int i, int parts, int size, const int *edge)
{
    return edge[0] ? i & (parts - 1) : i < edge[1] / size ? edge[1] / size : i > edge[2] / size ? edge[2] / size : i;
}

/* a bit for each column whose peak is at least this, the first one lowest */
typedef struct { unsigned long long row[PARTS]; } Enough;

static inline void enough(Enough *e, unsigned char (*peaks)[PARTS], int least)
{
    int i, j;
    for (i = 0; i < PARTS; i++) {
        unsigned long long bits = 0;
        for (j = PARTS - 1; j >= 0; j--) {
            bits = bits << 1 | (peaks[i][j] >= least);
        }
        e->row[i] = bits;
    }
}

/* the first (step 1) or last (-1) column from from to to that is enough; to + step: none. edge: as for part() */
static inline int nearest(unsigned long long bits, int from, int to, int step, int parts, int size, const int *edge)
{
    int low = edge[1] / size, high = edge[2] / size, inside;

    if (edge[0]) {
        while (from != to + step && !(bits >> (from & (parts - 1)) & 1)) {
            from += step;
        }
        return from;
    }
    /* columns beyond the edge look like the one there */
    if (from < low || from > high) {
        inside = from < low ? low : high;
        if (bits >> inside & 1) {
            return from;
        }
        if ((step > 0) != (from < low)) {
            return to + step;
        }
        from = inside;
    }
    inside = to < low ? low : to > high ? high : to;
    if (step > 0) {
        if (from > to || from > inside) {
            return to + step;
        }
        bits = bits >> from << from & ~0ULL >> (63 - inside);
        return bits ? __builtin_ctzll(bits) : to + step;
    }
    if (from < to || from < inside) {
        return to + step;
    }
    bits = bits >> inside << inside & ~0ULL >> (63 - from);
    return bits ? 63 - __builtin_clzll(bits) : to + step;
}

/* is: for LEAST(the sprite's alpha) */
#define LEAST(alpha) ((alpha) ? 127 / (alpha) : 256) /* one less than needed */
static inline int strips(Strip *out, const Vertex *v, const Enough *is, int w, int h, int edge[2][3])
{
    float x0 = (v[0].x + 1) * (PICTURE_W / 2), x1 = (v[2].x + 1) * (PICTURE_W / 2), y0 = (1 - v[0].y) * (PICTURE_H / 2), y1 = (1 - v[2].y) * (PICTURE_H / 2);
    float u0 = v[0].u / v[0].q, v0 = v[0].v / v[0].q, u = (v[2].u / v[2].q - u0) / (x1 - x0), down = (v[2].v / v[2].q - v0) / (y1 - y0); /* texels for each pixel */
    float top = y0 < y1 ? y0 : y1, bottom = y0 < y1 ? y1 : y0, left = x0 < x1 ? x0 : x1, right = x0 < x1 ? x1 : x0;
    int partW = w > PARTS ? w / PARTS : 1, partH = h > PARTS ? h / PARTS : 1;
    int y, high, count = 0, row;

    top = top < 0 ? 0 : top, left = left < 0 ? 0 : left, bottom = bottom > PICTURE_H ? PICTURE_H : bottom, right = right > PICTURE_W ? PICTURE_W : right;
    if (top >= bottom || left >= right) {
        return 0;
    }
    high = (bottom - top) / STRIPS + 1;
    high = high < 8 ? 8 : high;
    for (y = top; y < bottom; y += high) {
        /* a pixel mixes the texel it is in and the next; one pixel more on each side for what is rounded */
        float a = v0 + (y - 1 - y0) * down, b = v0 + (y + high + 1 - y0) * down, c = u0 + (left - 1 - x0) * u, d = u0 + (right + 1 - x0) * u, from = right, to = left;
        int rows[2] = {floorf((a < b ? a : b) / partH), floorf(((a < b ? b : a) + 1.1f) / partH)}, columns[2] = {floorf((c < d ? c : d) / partW), floorf(((c < d ? d : c) + 1.1f) / partW)};
        for (row = rows[0]; row <= rows[1]; row++) {
            unsigned long long bits = is->row[part(row, h / partH, partH, edge[1])];
            int ends[2];
            if (!bits) {
                continue;
            }
            ends[0] = nearest(bits, columns[0], columns[1], 1, w / partW, partW, edge[0]);
            ends[1] = nearest(bits, columns[1], columns[0], -1, w / partW, partW, edge[0]);
            if (ends[0] <= columns[1]) {
                float e = x0 + (ends[0] * partW - 1.1f - u0) / u, f = x0 + ((ends[1] + 1) * partW + 0.1f - u0) / u;
                from = e < from ? e : from, from = f < from ? f : from, to = e > to ? e : to, to = f > to ? f : to;
            }
        }
        if (!u) { /* one column of the texture all over */
            from = left, to = right;
        }
        from = from - 1 < left ? left : from - 1, to = to + 2 > right ? right : to + 2;
        if (from < to) {
            Strip new = {from, y, to + 1, y + high};
            if (count && out[count - 1].left == new.left && out[count - 1].right == new.right && out[count - 1].bottom == new.top) {
                out[count - 1].bottom = new.bottom;
            } else {
                out[count++] = new;
            }
        }
    }
    return count;
}
#endif
