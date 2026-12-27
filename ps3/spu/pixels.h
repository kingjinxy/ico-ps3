/* The PS2's pixel arithmetic of exact.fp, two pixels at a time. Plain GCC vectors: also built for the PC, to compare it with exact.fp. */
#include "effects.h"
typedef short Two __attribute__((vector_size(16)));           /* two pixels, 16 bits a colour: alpha, red, green, blue */
typedef unsigned short Twou __attribute__((vector_size(16)));
typedef unsigned char Bytes __attribute__((vector_size(16)));
typedef unsigned int Words __attribute__((vector_size(16)));
#ifdef __SPU__
#define WIDEN ((Bytes){16, 0, 16, 1, 16, 2, 16, 3, 16, 4, 16, 5, 16, 6, 16, 7})
#define WIDEN2 ((Bytes){16, 8, 16, 9, 16, 10, 16, 11, 16, 12, 16, 13, 16, 14, 16, 15})
#define NARROW ((Bytes){1, 3, 5, 7, 9, 11, 13, 15, 17, 19, 21, 23, 25, 27, 29, 31})
#else
#define WIDEN ((Bytes){0, 16, 1, 16, 2, 16, 3, 16, 4, 16, 5, 16, 6, 16, 7, 16})
#define WIDEN2 ((Bytes){8, 16, 9, 16, 10, 16, 11, 16, 12, 16, 13, 16, 14, 16, 15, 16})
#define NARROW ((Bytes){0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30})
#endif
/* the first of each pixel's four numbers, four times */
#define SPREAD ((Bytes){0, 1, 0, 1, 0, 1, 0, 1, 8, 9, 8, 9, 8, 9, 8, 9})
#define PICK(mask, yes, no) (((yes) & (mask)) | ((no) & ~(mask)))
#define ALL(x) ((Two){(x), (x), (x), (x), (x), (x), (x), (x)})
#define EACH(p, q) ((Two){(p), (p), (p), (p), (q), (q), (q), (q)})

static inline Two widen(Words w, int second)
{
    return second ? (Two)__builtin_shuffle((Bytes)w, (Bytes){0}, WIDEN2) : (Two)__builtin_shuffle((Bytes)w, (Bytes){0}, WIDEN);
}

#define INLINE static inline __attribute__((always_inline))
enum { GROUP = 8 }; /* pixels at a time: enough that the SPU need not wait for its own results */

/* For two pixels of the target: which bytes of 8 texels make their first and second texels, widened, and the second's weights.
 * at: where those 8 begin; far: pairs whose texels lie further apart, as where the texture begins anew */
typedef struct {
    struct { Bytes a, b; Two w; } two[WIDEST / 2];
    unsigned short at[WIDEST / 2] __attribute__((aligned(16))), far[WIDEST / 2];
    int fars;
} Pairs;

static void pairs(const Places *p, int from, int to, Pairs *out)
{
    int x, i, c;
    for (out->fars = 0, x = from; x < to; x += 2) {
        const unsigned short *a = p->a + x, *b = p->b + x;
        int low = a[0] < a[1] ? a[0] : a[1], high = a[0] < a[1] ? a[1] : a[0], least = b[0] < b[1] ? b[0] : b[1], most = b[0] < b[1] ? b[1] : b[0];
        unsigned char first[16], second[16];

        low = low < least ? low : least, high = high > most ? high : most;
        low = low > WIDEST - 8 ? WIDEST - 8 : low & ~3;
        if (high - low > 7) {
            out->far[out->fars++] = x;
            low = 0;
        }
        for (i = 0; i < 2; i++) {
            for (c = 0; c < 4; c++) { /* 128: a zero */
                first[8 * i + 2 * c] = second[8 * i + 2 * c] = 128;
                first[8 * i + 2 * c + 1] = ((a[i] - low) & 7) * 4 + c, second[8 * i + 2 * c + 1] = ((b[i] - low) & 7) * 4 + c;
            }
        }
        out->at[x / 2] = low * 4;
        __builtin_memcpy(&out->two[x / 2].a, first, 16);
        __builtin_memcpy(&out->two[x / 2].b, second, 16);
        out->two[x / 2].w = EACH(p->w[x], p->w[x + 1]);
    }
}

INLINE Two pick(Bytes first, Bytes second, Bytes which)
{
#ifdef __SPU__
    return (Two)spu_shuffle((vec_uchar16)first, (vec_uchar16)second, (vec_uchar16)which);
#else
    Two two;
    for (int i = 0; i < 8; i++) {
        int n = which[2 * i + 1];
        two[i] = n < 16 ? first[n] : second[n - 16];
    }
    return two;
#endif
}

/* a line of the texture, smoothed sideways: one for all lines of the target that read it */
static void sideways(const unsigned int *line, const Places *at, const Pairs *p, int from, int to, Two *out)
{
    int x, i;
    for (x = from; x < to; x += GROUP) {
        Two a[GROUP / 2], b[GROUP / 2], new[GROUP / 2];
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 2; i++) {
            const Bytes *from = (const Bytes *)((const char *)line + p->at[x / 2 + i]);
            Bytes first = from[0], second = from[1];
            a[i] = pick(first, second, p->two[x / 2 + i].a), b[i] = pick(first, second, p->two[x / 2 + i].b);
        }
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 2; i++) {
            new[i] = a[i] + (((b[i] - a[i]) * p->two[x / 2 + i].w) >> 4);
        }
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 2; i++) {
            out[x / 2 + i] = new[i];
        }
    }
    for (i = 0; i < p->fars; i++) {
        const unsigned short *a, *b;
        x = p->far[i], a = at->a + x, b = at->b + x;
        Words w = {line[a[0]], line[a[1]], line[b[0]], line[b[1]]};
        Two one = widen(w, 0), two = widen(w, 1);
        out[x / 2] = one + (((two - one) * p->two[x / 2].w) >> 4);
    }
}

/* stored 255 for 128 */
#define HALVE(m) (((m) + ((m) >> 8) + 1) >> 8)

/* A line of the target, from two such lines. The last five are the same for the whole line: constants, so that each kind gets its own loop.
 * usual: 0, or USUAL, SOLID or PLAIN, see effects.h. */
INLINE void lineOf(const Op *op, const unsigned short *alphas, const Two *upper, const Two *lower, int weight, unsigned int *to,
                   const int blends, const int factor, const int mix, const int usual)
{
    const Two w = ALL(weight), most = ALL(255), source = ALL(op->source), under = ALL(op->under), fix = ALL(op->fix);
    const Twou tint = {op->tint[0], op->tint[1], op->tint[2], op->tint[3], op->tint[0], op->tint[1], op->tint[2], op->tint[3]};
    const Two onlyAlpha = {-1, 0, 0, 0, -1, 0, 0, 0}, tests = ALL(!usual && op->flags & ON_ALPHA ? -1 : 0), want = ALL(op->flags & WANT_ALPHA ? -1 : 0);
    const Words keep = {op->keep, op->keep, op->keep, op->keep};
    const Twou k128 = (Twou)ALL(128), k127 = (Twou)ALL(127), k64 = (Twou)ALL(64), k255 = (Twou)ALL(255), kC = (Twou)ALL(ALPHA_ADD);
    int x, i;

    for (x = op->x0 & ~(GROUP - 1); x < op->x1; x += GROUP) {
        Words *out = (Words *)(to + x), old[GROUP / 4], result[GROUP / 4];
        Two t[GROUP / 2], p[GROUP / 2], new[GROUP / 2];
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 2; i++) {
            Two a = upper[x / 2 + i], b = lower[x / 2 + i];
            t[i] = a + (((b - a) * w) >> 4);
        }
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 4; i++) {
            old[i] = out[i];
            p[2 * i] = widen(old[i], 0), p[2 * i + 1] = widen(old[i], 1);
        }
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 2; i++) {
            Two c = t[i], drawn, stored, d;
            if (usual) {
                Twou m = (Twou)c * (usual == PLAIN ? (Twou)ALL(op->tint[0]) : k128) + kC;
                m = HALVE(m);
                drawn = (Two)m, stored = (Two)((m * k255 + k64) >> 7);
                if (usual == SOLID) {
                    drawn = (Two)k128, stored = most;
                }
            } else {
                unsigned short one = alphas[c[0]], two = alphas[c[4]];
                drawn = EACH(one >> 8, two >> 8), stored = EACH(one & 255, two & 255);
            }
            if (!usual || usual == PLAIN) {
                c = (Two)(((Twou)c * tint) >> 7);
                c = PICK(c > most, most, c);
            }
            if (blends) {
                if (factor == 2) {
                    d = fix;
                } else if (factor == 0) {
                    d = usual ? (Two)__builtin_shuffle((Bytes)drawn, SPREAD) : drawn;
                } else {
                    Twou m = (Twou)p[i] * k128 + k127;
                    d = (Two)__builtin_shuffle((Bytes)(HALVE(m)), SPREAD);
                }
                if (mix) { /* between the two: cannot leave 0 to 255 */
                    c = p[i] + (((c - p[i]) * d) >> 7);
                } else {
                    c = p[i] + (((c * source + p[i] * under) * d) >> 7);
                    c = PICK(c > most, most, c);
                    c = PICK(c < ALL(0), ALL(0), c);
                }
            }
            new[i] = PICK(onlyAlpha, stored, c);
            if (!usual) { /* alpha 255: 128 or more on the PS2 */
                Two is = (Two)__builtin_shuffle((Bytes)(p[i] == most), SPREAD);
                new[i] = PICK(tests & (is ^ want), p[i], new[i]);
            }
        }
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 4; i++) {
            result[i] = (Words)__builtin_shuffle((Bytes)new[2 * i], (Bytes)new[2 * i + 1], NARROW);
            if (!usual) {
                result[i] = PICK(keep, old[i], result[i]);
            }
        }
#pragma GCC unroll 4
        for (i = 0; i < GROUP / 4; i++) {
            out[i] = result[i];
        }
    }
}

static void line(const Op *op, const unsigned short *alphas, const Two *upper, const Two *lower, int weight, unsigned int *to)
{
    const int from = op->x0 & ~(GROUP - 1), end = (op->x1 + GROUP - 1) & ~(GROUP - 1), blends = op->flags & BLEND;
    const int usual = op->flags & USUAL, mix = op->source == 1 && op->under == -1;
    unsigned int before[GROUP], after[GROUP];
    int i, edges = from != op->x0 || end != op->x1;

    for (i = 0; edges && i < GROUP; i++) { /* a few pixels more are written than belong to it: put those back */
        before[i] = to[from + i], after[i] = to[end - GROUP + i];
    }
    if (op->flags & SOLID && blends && op->factor == 2 && mix) {
        lineOf(op, alphas, upper, lower, weight, to, 1, 2, 1, SOLID);
    } else if (op->flags & PLAIN && blends && op->factor == 0 && mix) {
        lineOf(op, alphas, upper, lower, weight, to, 1, 0, 1, PLAIN);
    } else if (usual && !blends) {
        lineOf(op, alphas, upper, lower, weight, to, 0, 0, 0, USUAL);
    } else if (usual && op->factor == 2 && mix) {
        lineOf(op, alphas, upper, lower, weight, to, 1, 2, 1, USUAL);
    } else if (usual && op->factor == 2) {
        lineOf(op, alphas, upper, lower, weight, to, 1, 2, 0, USUAL);
    } else if (usual && op->factor == 1) {
        lineOf(op, alphas, upper, lower, weight, to, 1, 1, 0, USUAL);
    } else if (!blends) {
        lineOf(op, alphas, upper, lower, weight, to, 0, 0, 0, 0);
    } else if (op->factor == 2) {
        lineOf(op, alphas, upper, lower, weight, to, 1, 2, 0, 0);
    } else if (op->factor == 1) {
        lineOf(op, alphas, upper, lower, weight, to, 1, 1, 0, 0);
    } else {
        lineOf(op, alphas, upper, lower, weight, to, 1, 0, 0, 0);
    }
    for (i = 0; edges && i < GROUP; i++) {
        if (from + i < op->x0) {
            to[from + i] = before[i];
        }
        if (end - GROUP + i >= op->x1) {
            to[end - GROUP + i] = after[i];
        }
    }
}
