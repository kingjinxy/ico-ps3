/*
 * The SPUs' pixel arithmetic (spu/pixels.h) against exact.fp's steps, on this PC, with random pixels:
 * gcc -O2 -w -Ips3/spu ps3/tests/pixels.c -o /tmp/pixels -lm && /tmp/pixels
 * Known difference: blends by the picture's own alpha, which is stored as 255 for 128. The SPUs undo that first; exact.fp does not, and is 1 off at times.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pixels.h"

enum { WIDE = 1024, LINES = 40000 };
#define LITTLE_MORE (1 / 256.0f) /* as in gs.c */

static float mix(float a, float b, float weight) { return a + floorf((b - a) * weight + LITTLE_MORE); }

static void wanted(const Op *op, const Places *at, int x, int weight, const unsigned char *upper, const unsigned char *lower, const unsigned char *under,
                   float alphaX, float alphaY, unsigned char *out)
{
    int a = at->a[x] * 4, b = at->b[x] * 4, c, passes = !(op->flags & ON_ALPHA) || (under[0] == 255) == !!(op->flags & WANT_ALPHA);
    float t[4], by, w = at->w[x] / 16.0f;

    for (c = 0; c < 4; c++) {
        t[c] = mix(mix(upper[a + c], upper[b + c], w), mix(lower[a + c], lower[b + c], w), weight / 16.0f);
        t[c] = fminf(floorf((c ? t[c] : t[c] * alphaX + alphaY) * op->tint[c] / 128 + LITTLE_MORE), 255);
    }
    by = op->factor == 0 ? t[0] / 128 : op->factor == 1 ? under[0] / 255.0f : op->fix / 128.0f;
    for (c = 0; c < 4; c++) {
        float r = !c ? t[0] * 255 / 128 : op->flags & BLEND ? floorf((t[c] * op->source + under[c] * op->under) * by + LITTLE_MORE) + under[c] : t[c];
        out[c] = !passes || (op->keep >> 8 * c & 255) ? under[c] : (int)(fminf(fmaxf(r, 0), 255) + 0.5f);
    }
}

int main(void)
{
    static unsigned int upper[WIDE] __attribute__((aligned(16))), lower[WIDE] __attribute__((aligned(16))), before[WIDE] __attribute__((aligned(16))), after[WIDE] __attribute__((aligned(16)));
    static unsigned short alphas[256];
    static Places at;
    static Pairs two;
    static Two smoothUpper[WIDE / 2], smoothLower[WIDE / 2];
    long fars = 0, all = 0, wrong = 0, other = 0, far = 0;
    int k, i, c;

    for (k = 0; k < LINES; k++) {
        static const int sources[4] = {1, 0, -1, 1}, unders[4] = {-1, 1, 0, 0};
        Op op = {0};
        int weight = rand() % 16, way = rand() % 4, kind = k % 4, usual = kind == 0; /* USUAL, SOLID, PLAIN, neither */
        float alphaX = kind == 1 || (kind == 3 && k % 5 == 0) ? 0 : 128 / 255.0f, alphaY = alphaX ? LITTLE_MORE : 128;

        op.x0 = rand() % 900, op.x1 = op.x0 + 1 + rand() % (960 - op.x0);
        op.source = sources[way], op.under = unders[way], op.factor = rand() % 3, op.fix = rand() % 129;
        op.flags = rand() % 2 ? BLEND : 0;
        if (kind && kind < 3 && k % 8 < 4) { /* what they have loops for */
            op.flags |= BLEND, op.source = 1, op.under = -1, op.factor = kind == 1 ? 2 : 0;
        }
        if (kind < 3) {
            op.flags |= kind == 0 ? USUAL : kind == 1 ? SOLID : PLAIN | TINTED;
        } else {
            op.flags |= TINTED | (rand() % 4 ? 0 : ON_ALPHA) | (rand() % 2 ? WANT_ALPHA : 0);
        }
        for (i = 0; i < 4; i++) {
            op.tint[i] = kind < 2 ? 128 : i ? rand() % 256 : rand() % 129;
            op.keep |= kind < 3 || rand() % 6 ? 0 : 255u << 8 * i;
        }
        for (i = 0; i < 256; i++) {
            int a = floorf((i * alphaX + alphaY) * op.tint[0] / 128 + LITTLE_MORE);
            alphas[i] = a << 8 | (a > 127 ? 255 : (a * 255 + 64) / 128);
        }
        for (i = 0; i < WIDE; i++) {
            int a = rand() % 129;
            upper[i] = rand() * 2u ^ rand(), lower[i] = rand() * 2u ^ rand(), before[i] = rand() * 2u ^ rand();
            *(unsigned char *)&before[i] = a > 127 ? 255 : (a * 255 + 64) / 128;
            at.a[i] = rand() % WIDE, at.b[i] = rand() % WIDE, at.w[i] = rand() % 16;
        }
        if (k % 8 < 6) { /* in order, as the game has them: texels of 1 to 2 pixels, some of them from where the texture begins anew */
            float step = (rand() % 1000 + 1) / 1000.0f, wide = 1 + rand() % 1000 / 1000.0f, start = rand() % 300 - 20;
            for (i = 0; i < WIDE; i++) {
                int n = floorf(start + i * step);
                at.a[i] = (int)(n * wide + WIDE) % WIDE, at.b[i] = (int)((n + 1) * wide + WIDE) % WIDE;
            }
        }
        pairs(&at, op.x0 & ~(GROUP - 1), (op.x1 + GROUP - 1) & ~(GROUP - 1), &two), fars += two.fars, all += (op.x1 - op.x0) / 2;
        memcpy(after, before, sizeof after);
        sideways(upper, &at, &two, op.x0 & ~(GROUP - 1), (op.x1 + GROUP - 1) & ~(GROUP - 1), smoothUpper);
        sideways(lower, &at, &two, op.x0 & ~(GROUP - 1), (op.x1 + GROUP - 1) & ~(GROUP - 1), smoothLower);
        line(&op, alphas, smoothUpper, smoothLower, weight, after);
        for (i = 0; i < WIDE; i++) {
            unsigned char want[4], *got = (unsigned char *)&after[i];
            int most = 0;
            memcpy(want, &before[i], 4);
            if (i >= op.x0 && i < op.x1) {
                wanted(&op, &at, i, weight, (void *)upper, (void *)lower, (void *)&before[i], alphaX, alphaY, want);
            }
            for (c = 0; c < 4; c++) {
                most = abs(want[c] - got[c]) > most ? abs(want[c] - got[c]) : most;
            }
            if (op.factor == 1 && op.flags & BLEND) {
                other += most > 0, far += most > 1;
            } else {
                wrong += most > 0;
            }
        }
    }
    printf("pairs looked up one by one: %ld of %ld\n", fars, all);
    printf("%d pixels, wrong: %ld; by the picture's alpha: %ld differ, %ld by more than 1\n", LINES * WIDE, wrong, other, far);
    return wrong || far;
}
