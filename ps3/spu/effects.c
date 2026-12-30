/*
 * Full-screen effects as the PS2's graphics chip makes them, on SPUS SPUs. The RSX copies the pictures to main memory, writes READY and waits; the
 * SPUs do the chain's sprites one after another, each SPU some of the lines, and write DONE.
 */
#include <spu_intrinsics.h>
#include <spu_mfcio.h>
#include "pixels.h"

enum { LINES = 4, KEPT = 4, WIDE = WIDEST * 4 };
static Setup setup;
static Chain chain;
static Gate gate;
static Op ops[OPS];
static Places across, down;
static Pairs two;
static unsigned short alphas[256] __attribute__((aligned(128)));
static unsigned int block[3][LINES * WIDEST] __attribute__((aligned(128)));
static unsigned int texture[KEPT][WIDEST] __attribute__((aligned(128)));
static int kept[KEPT];
static Two smooth[2][WIDEST / 2];
static int smoothOf[2];
static unsigned int phase, me;

static void done(unsigned int tags)
{
    mfc_write_tag_mask(tags);
    mfc_read_tag_status_all();
}

static void get(void *to, unsigned int from, unsigned int size, int tag)
{
    for (; size > 16384; size -= 16384, from += 16384, to = (char *)to + 16384) {
        mfc_get(to, from, 16384, tag, 0, 0);
    }
    mfc_get(to, from, size, tag, 0, 0);
}

static void put(const void *from, unsigned int to, unsigned int size, int tag)
{
    for (; size > 16384; size -= 16384, to += 16384, from = (const char *)from + 16384) {
        mfc_put((void *)from, to, 16384, tag, 0, 0);
    }
    mfc_put((void *)from, to, size, tag, 0, 0);
}

static void look(void)
{
    mfc_getllar(&gate, setup.gate, 0, 0);
    mfc_read_atomic_status();
}

/* until all SPUs are here; 0 to stop */
static int together(void)
{
    do {
        look();
        gate.passed++;
        mfc_putllc(&gate, setup.gate, 0, 0);
    } while (mfc_read_atomic_status() & MFC_PUTLLC_STATUS);
    for (phase += SPUS; ; ) {
        look();
        if (gate.quit) {
            return 0;
        }
        if ((int)(gate.passed - phase) >= 0) {
            return 1;
        }
        spu_readch(SPU_RdEventStat); /* until somebody has written there */
        spu_writech(SPU_WrEventAck, MFC_LLR_LOST_EVENT);
    }
}

/* the texture's line, read ahead if possible */
static unsigned int *fetch(const Op *op, int n, int now)
{
    int slot = n % KEPT;
    if (kept[slot] != n) {
        done(1 << (8 + slot));
        get(texture[slot], op->from + n * op->fromPitch, op->fromPitch, 8 + slot);
        kept[slot] = n;
    }
    if (now) {
        done(1 << (8 + slot));
    }
    return texture[slot];
}

static const Two *smoothed(const Op *op, int n, int other)
{
    int i = smoothOf[0] == n ? 0 : smoothOf[1] == n ? 1 : -1;
    if (i < 0) {
        i = smoothOf[0] == other; /* not over the one the other line needs */
        sideways(fetch(op, n, 1), &across, &two, op->x0 & ~(GROUP - 1), (op->x1 + GROUP - 1) & ~(GROUP - 1), smooth[i]);
        smoothOf[i] = n;
    }
    return smooth[i];
}

static void sprite(const Op *op)
{
    int count = op->y1 - op->y0, y = op->y0 + count * me / SPUS, end = op->y0 + count * (me + 1) / SPUS, i, n, turn = 0;
    int reads = !(op->flags & WHOLE), last = down.a[end > y ? end - 1 : y];

    for (i = 0; i < KEPT; i++) {
        kept[i] = -1;
    }
    smoothOf[0] = smoothOf[1] = -1;
    pairs(&across, op->x0 & ~(GROUP - 1), (op->x1 + GROUP - 1) & ~(GROUP - 1), &two);
    if (reads && y < end) {
        n = end - y < LINES ? end - y : LINES;
        get(block[0], op->to + y * op->toPitch, n * op->toPitch, 0);
    }
    for (; y < end; y += LINES, turn = (turn + 1) % 3) {
        int next = (turn + 1) % 3;
        n = end - y < LINES ? end - y : LINES;
        if (y + LINES < end) {
            int m = end - y - LINES < LINES ? end - y - LINES : LINES;
            done(1 << next);
            if (reads) {
                get(block[next], op->to + (y + LINES) * op->toPitch, m * op->toPitch, next);
            }
        }
        done(1 << turn);
        for (i = 0; i < n; i++) {
            int weight = down.w[y + i], a = down.a[y + i], b = weight ? down.b[y + i] : a;
            const Two *upper = smoothed(op, a, b), *lower = b == a ? upper : smoothed(op, b, a);
            if (b < last) {
                fetch(op, b + 1, 0);
            }
            line(op, alphas, upper, lower, weight, block[turn] + i * op->toPitch / 4);
        }
        put(block[turn], op->to + y * op->toPitch, n * op->toPitch, turn);
    }
    done(0xFFFF);
}

int main(unsigned long long where, unsigned long long which)
{
    static unsigned int word[4] __attribute__((aligned(16)));
    unsigned int seq, i, start = 0, began, worked;

    me = which;
    mfc_get(&setup, where, sizeof setup, 0, 0, 0);
    done(1);
    spu_writech(SPU_WrDec, 0xFFFFFFFF);
    spu_writech(SPU_WrEventMask, MFC_LLR_LOST_EVENT);
    for (seq = 1; ; seq++) {
        if (me == 0) {
            for (;;) {
                mfc_get(word, setup.ready, 4, 0, 0, 0);
                done(1);
                if ((int)(word[0] - seq) >= 0) {
                    break;
                }
                look();
                if (gate.quit) {
                    return 0;
                }
                for (i = 0; i < 200; i++) { /* not all the time */
                    __asm__ volatile("nop");
                }
            }
            start = spu_readch(SPU_RdDec);
        }
        if (!together()) {
            return 0;
        }
        mfc_get(&chain, setup.chains + seq % CHAINS * sizeof chain, sizeof chain, 0, 0, 0);
        done(1);
        get(ops, chain.ops, chain.count * sizeof(Op), 0);
        done(1);
        for (i = worked = 0; i < chain.count; i++) {
            const Op *op = &ops[i];
            get(&down, op->down, sizeof down, 0);
            get(&across, op->across, sizeof across, 0);
            get(alphas, op->alphas, sizeof alphas, 0);
            done(1);
            began = spu_readch(SPU_RdDec);
            sprite(op);
            worked += began - spu_readch(SPU_RdDec);
            if (!together()) {
                return 0;
            }
        }
        if (me == 0) {
            chain.worked = worked;
            chain.ticks = start - spu_readch(SPU_RdDec);
            mfc_put(&chain, setup.chains + seq % CHAINS * sizeof chain, sizeof chain, 0, 0, 0);
            done(1);
            word[0] = seq;
            mfc_putb(word, setup.done, 4, 0, 0, 0);
            done(1);
        }
    }
}
