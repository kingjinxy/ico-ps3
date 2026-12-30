/*
 * For each job of the PPU, the RSX's commands that draw something only where it changes the picture: dust (sprinkle() in src/gs.c), and Ico's shadow
 * (shadowParts()). One SPU.
 * The first line of the commands is written last: until then their first word is a jump to itself, and the RSX waits there.
 */
#include <stddef.h>
#include <string.h>
#include <spu_mfcio.h>
#include "../src/size.h"
#include "strips.h"

enum { LINE = 32, BLOCK = 2048 }; /* words */
enum { KNOWN = 32 }; /* alphas from 1 on; 0 is for all others */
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

/* the same, only in this part of the screen and of the job's */
static void piece(int left, int top, int right, int bottom, int first)
{
    const int *box = in.job.scissor;

    left = left > box[0] ? left : box[0], top = top > box[1] ? top : box[1];
    right = right < box[2] ? right : box[2], bottom = bottom < box[3] ? bottom : box[3];
    if (left < right && top < bottom) {
        word(0x000808C0); /* the scissor */
        word((right - left) << 16 | left);
        word((bottom - top) << 16 | top);
        quad(first);
    }
}

/* is b, with depth other, nowhere behind a and at least as large? By more than a pixel, or both reach past the picture */
static int hides(const Strip *b, float other, const Strip *a, float z)
{
    return other >= z && (b->left < a->left || !b->left) && (b->top < a->top || !b->top) && (b->right > a->right || b->right == PICTURE_W)
        && (b->bottom > a->bottom || b->bottom == PICTURE_H);
}

/* The dust's alphas first become 0. Not again where the dust just before has done so: what that dust has stored since is small. */
static void covers(void)
{
    static Strip whole[SPRITES], before[SPRITES];
    static float depth[SPRITES];
    static int had;
    int i, j, old = had = in.job.follows ? had : 0;

    for (i = 0; i < in.job.count; i++) {
        const Vertex *v = &in.corners[4 * i];
        float x0 = (v[0].x + 1) * (PICTURE_W / 2), x1 = (v[2].x + 1) * (PICTURE_W / 2), y0 = (1 - v[0].y) * (PICTURE_H / 2), y1 = (1 - v[2].y) * (PICTURE_H / 2);
        float edges[4] = {x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, x0 < x1 ? x1 : x0, y0 < y1 ? y1 : y0};
        for (j = 0; j < 4; j++) {
            float most = j & 1 ? PICTURE_H : PICTURE_W;
            edges[j] = edges[j] < 0 ? 0 : edges[j] > most ? most : edges[j];
        }
        whole[i] = (Strip){edges[0], edges[1], edges[2], edges[3]};
    }
    for (i = 0; i < in.job.count; i++) {
        const Strip *a = &whole[i];
        float z = in.corners[4 * i].z;
        if (a->left >= a->right || a->top >= a->bottom) { /* beside the picture */
            continue;
        }
        for (j = 0; j < in.job.count; j++) {
            const Strip *b = &whole[j];
            float other = in.corners[4 * j].z;
            if (j != i && (other > z || j < i) && hides(b, other, a, z)) {
                break;
            }
        }
        if (j < in.job.count) {
            continue;
        }
        for (j = 0; j < old && !hides(&before[j], depth[j], a, z); j++) {
        }
        if (j == old) {
            quad(in.job.first + 4 * i);
            if (had < SPRITES) {
                before[had] = *a, depth[had++] = z;
            }
        }
    }
}

static void draws(void)
{
    static Enough known[KNOWN]; /* by the sprites' alpha, for the texture of */
    static unsigned char of[PARTS][PARTS], has[KNOWN];
    static int peak;
    Strip parts[STRIPS + 1];
    int i, j, n;

    if (!peak || memcmp(of, in.peaks, sizeof of)) {
        memcpy(of, in.peaks, sizeof of);
        memset(has, 0, sizeof has);
        for (peak = 1, i = 0; i < PARTS * PARTS; i++) {
            int p = ((unsigned char *)of)[i];
            peak = p > peak ? p : peak;
        }
    }
    for (i = 0; i < in.job.count; i++) {
        int alpha = in.corners[4 * i].color[3], k = alpha < KNOWN ? alpha : 0;
        if (LEAST(alpha) > peak) { /* adds nothing */
            continue;
        }
        if (!has[k] || !k) {
            enough(&known[k], of, LEAST(alpha));
            has[k] = 1;
        }
        n = strips(parts, &in.corners[4 * i], &known[k], in.job.w, in.job.h, in.job.edge);
        for (j = 0; j < n; j++) {
            piece(parts[j].left, parts[j].top, parts[j].right, parts[j].bottom, in.job.first + 4 * i);
        }
    }
}

/* The screen in squares of 16 of the game's pixels: 1 where one of the shadow's pictures has an alpha other than 0, or is smoothed with such a place. */
enum { SQUARE = 16, ROWS = 448 / SQUARE, COLUMNS = 512 / SQUARE };
static unsigned char live[ROWS + 1][COLUMNS]; /* one row more: ends the last piece */

static void find(unsigned int from, int side)
{
    static unsigned int block[4096] __attribute__((aligned(128)));
    int wide = 512 / side, rows = 448 / wide + 1, step = side > 64 ? 4 : 1, high = 4096 / side, x, y, i, j; /* wide: the game's pixels for one of these */

    for (y = 0; y < rows; y++) {
        const unsigned int *line = &block[y % high * side];
        if (y % high == 0) {
            mfc_get(block, from + y * side * 4, sizeof block, 0, 0, 0);
            done();
        }
        for (x = 0; x < side; x += step) {
            unsigned int any = step == 1 ? line[x] : line[x] | line[x + 1] | line[x + 2] | line[x + 3];
            if (any >> 24) {
                int left = (x - 1) * wide, right = (x + step + 1) * wide - 1, top = (y - 1) * wide, bottom = (y + 2) * wide - 1;
                left = left < 0 ? 0 : left / SQUARE, top = top < 0 ? 0 : top / SQUARE;
                right = right > 511 ? COLUMNS - 1 : right / SQUARE, bottom = bottom > 447 ? ROWS - 1 : bottom / SQUARE;
                for (i = top; i <= bottom; i++) {
                    for (j = left; j <= right; j++) {
                        live[i][j] = 1;
                    }
                }
            }
        }
    }
}

static void shadow(void)
{
    static unsigned int label[4] __attribute__((aligned(16)));
    int i, j, k, top = 0;

    do { /* until the RSX has copied them */
        mfc_get(label, in.job.label, 16, 0, 0, 0);
        done();
    } while ((int)(label[0] - in.job.number) < 0);
    memset(live, 0, sizeof live);
    find(in.job.pictures, 256);
    find(in.job.pictures + 256 * 256 * 4, 128);
    find(in.job.pictures + (256 * 256 + 128 * 128) * 4, 64);
    for (i = 0; in.job.repeats && i < ROWS; i++) { /* the other side counts too */
        for (j = 0; j < COLUMNS; j++) {
            live[i][j] |= !i || !j || j == COLUMNS - 1;
        }
    }
    for (i = 1; i <= ROWS; i++) {
        if (i < ROWS && !memcmp(live[i], live[top], COLUMNS)) {
            continue; /* rows that are the same are drawn as one */
        }
        for (j = 0; j < COLUMNS; j = k) {
            for (k = j + 1; k < COLUMNS && live[top][k] == live[top][j]; k++) {
            }
            if (live[top][j]) {
                piece(ACROSS(j * SQUARE, 512), DOWN(top * SQUARE, 512), ACROSS(k * SQUARE, 512), DOWN(i * SQUARE, 512), in.job.first);
            }
        }
        top = i;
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
        if (!in.job.pictures) {
            begin(slot + offsetof(Slot, cover));
            covers();
            end(slot + offsetof(Slot, cover));
        }
        begin(slot + offsetof(Slot, draws));
        if (in.job.pictures) {
            shadow();
        } else {
            draws();
        }
        end(slot + offsetof(Slot, draws));
    }
}
