/*
 * Dust: for each job of the PPU (sprinkle() in src/gs.c), the RSX's commands that draw its sprites only where they add something. One SPU.
 * The first line of the commands is written last: until then their first word is a jump to itself, and the RSX waits there.
 */
#include <stddef.h>
#include <spu_mfcio.h>
#include "../src/size.h"
#include "strips.h"

enum { LINE = 32, BLOCK = 2048 }; /* words */
static StripsGate gate;
static struct { Job job; unsigned char peaks[PARTS][PARTS]; Vertex corners[4 * SPRITES]; } __attribute__((aligned(128))) in; /* a Slot's beginning */
static unsigned int out[LINE + BLOCK] __attribute__((aligned(128))); /* the first line stays */
static int count; /* words in out */
static unsigned int to; /* where out[LINE] goes */

static void done(void)
{
    mfc_write_tag_mask(1);
    mfc_read_tag_status_all();
}

static void word(unsigned int w)
{
    out[count++] = w;
    if (count == LINE + BLOCK) {
        mfc_put(out + LINE, to, BLOCK * 4, 0, 0, 0);
        done();
        to += BLOCK * 4, count = LINE;
    }
}

static void end(unsigned int start)
{
    word(RETURN);
    while (count % LINE) {
        word(0);
    }
    if (count > LINE) {
        mfc_put(out + LINE, to, (count - LINE) * 4, 0, 0, 0);
        done();
    }
    mfc_put(out, start, LINE * 4, 0, 0, 0);
    done();
}

static void begin(unsigned int start)
{
    out[0] = 0; /* instead of the jump */
    count = 1, to = start + LINE * 4;
}

/* as rsxDrawVertexArray() writes it: four corners from this one on */
static void quad(int first)
{
    static const unsigned int words[DRAW] = {0x400C1714, 0, 0, 0, 0x00041808, 8, 0x00041814, 3 << 24, 0x00041808, 0};
    int i;
    for (i = 0; i < DRAW; i++) {
        word(words[i] | (i == 7 ? first : 0));
    }
}

static void covers(void)
{
    static Strip whole[SPRITES];
    int i, j;

    for (i = 0; i < in.job.count; i++) {
        const Vertex *v = &in.corners[4 * i];
        float x0 = (v[0].x + 1) * (PICTURE_W / 2), x1 = (v[2].x + 1) * (PICTURE_W / 2), y0 = (1 - v[0].y) * (PICTURE_H / 2), y1 = (1 - v[2].y) * (PICTURE_H / 2);
        float edges[4] = {x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, x0 < x1 ? x1 : x0, y0 < y1 ? y1 : y0};
        for (j = 0; j < 4; j++) { /* one inside the other only if by a pixel, or by both reaching past the picture */
            float most = j & 1 ? PICTURE_H : PICTURE_W;
            edges[j] = edges[j] < 0 ? 0 : edges[j] > most ? most : edges[j];
        }
        whole[i] = (Strip){edges[0], edges[1], edges[2], edges[3]};
    }
    for (i = 0; i < in.job.count; i++) {
        const Strip *a = &whole[i];
        float z = in.corners[4 * i].z;
        for (j = 0; j < in.job.count; j++) {
            const Strip *b = &whole[j];
            float other = in.corners[4 * j].z;
            if (j != i && other >= z && (other > z || j < i) && (b->left < a->left || !b->left) && (b->top < a->top || !b->top)
                && (b->right > a->right || b->right == PICTURE_W) && (b->bottom > a->bottom || b->bottom == PICTURE_H)) {
                break;
            }
        }
        if (j == in.job.count) {
            quad(in.job.first + 4 * i);
        }
    }
}

static void draws(void)
{
    const int *box = in.job.scissor;
    Strip parts[STRIPS + 1];
    int i, j, n;

    for (i = 0; i < in.job.count; i++) {
        n = strips(parts, &in.corners[4 * i], in.peaks, in.job.w, in.job.h, in.job.edge);
        for (j = 0; j < n; j++) {
            int left = parts[j].left > box[0] ? parts[j].left : box[0], top = parts[j].top > box[1] ? parts[j].top : box[1];
            int right = parts[j].right < box[2] ? parts[j].right : box[2], bottom = parts[j].bottom < box[3] ? parts[j].bottom : box[3];
            if (left < right && top < bottom) {
                word(0x000808C0); /* the scissor */
                word((right - left) << 16 | left);
                word((bottom - top) << 16 | top);
                quad(in.job.first + 4 * i);
            }
        }
    }
}

int main(unsigned long long where)
{
    unsigned int seq = 0, slot;

    spu_writech(SPU_WrEventMask, MFC_LLR_LOST_EVENT);
    for (;;) {
        mfc_getllar(&gate, where, 0, 0);
        mfc_read_atomic_status();
        if (gate.posted == seq) {
            if (gate.quit) {
                return 0;
            }
            spu_readch(SPU_RdEventStat); /* until somebody has written there */
            spu_writech(SPU_WrEventAck, MFC_LLR_LOST_EVENT);
            continue;
        }
        slot = gate.slots + ++seq % SLOTS * sizeof(Slot);
        mfc_get(&in, slot, sizeof in.job + sizeof in.peaks, 0, 0, 0);
        done();
        for (count = 0; count < 4 * in.job.count; count += 512) { /* 16 KB */
            mfc_get(&in.corners[count], slot + offsetof(Slot, corners) + count * sizeof(Vertex), 512 * sizeof(Vertex), 0, 0, 0);
        }
        done();
        begin(slot + offsetof(Slot, cover));
        covers();
        end(slot + offsetof(Slot, cover));
        begin(slot + offsetof(Slot, draws));
        draws();
        end(slot + offsetof(Slot, draws));
    }
}
