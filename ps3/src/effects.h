/*
 * Part of gs.c: full-screen effects (motion blur, softening) on the SPUs, not the RSX: the same pixels in less time. See spu/effects.c.
 * Sprites that exact.fp would draw, that read a drawn picture and need no depth, are collected while nothing else is drawn. The pictures they use are
 * copied to main memory by the RSX, which then waits for the SPUs and copies the results back.
 * effectsMode: 1; 0 all on the RSX (make EXTRA=-DEFFECTS=0); 2 as 0, with the time of each kind of draw in the log.
 */
#include <math.h>
#include <lv2/spu.h>
#include <sys/spu.h>
#include <sys/memory.h>
#include "../spu/effects.h"

extern const unsigned char effects_elf[], strips_elf[];
#ifndef EFFECTS
#define EFFECTS 1
#endif
int effectsMode = EFFECTS, effectsTrips, effectsSprites;
float effectsTime, effectsWorked; /* the SPUs' part of the last list, in ms; of it, the first SPU at work, not waiting for the others */

static Op ops[OPS];
static Places places[OPS][2];
static unsigned short alphaPlaces[OPS][256] __attribute__((aligned(128)));
static Chain chains[CHAINS];
static Gate gate;
static Setup setup;
static StripsGate stripsGate; /* for sprinkle() in gs.c */
static Slot *slots;
static u32 slotsAt, shadowMain, shadowAt; /* for the RSX; where it puts Shadow.c's pictures */
static u32 *readyAt, *doneAt, chainSeq, listSeq, room, roomAt, roomLeft;
static int opCount, chainFirst, effectsOn; /* the chain now begins with ops[chainFirst] */
static struct { u32 main, at; int rows, changed; } copies[TARGETS]; /* rows: how many lines main memory has as they are now; changed: newer than the RSX's */
static Vertex recent[4]; /* the last four given to add() */

static void mark(int kind, int corners);

static int startSpus(const unsigned char *program, int count, const void *setup)
{
    sysSpuImage image;
    sys_spu_group_t group;
    sys_spu_thread_t thread;
    sysSpuThreadGroupAttribute groupAttribute = {8, "effects", 0, {0}};
    sysSpuThreadAttribute attribute = {"effects", 8, SPU_THREAD_ATTR_NONE};
    int e = sysSpuImageImport(&image, program, 0), i;

    e = e ? e : sysSpuThreadGroupCreate(&group, count, 100, &groupAttribute);
    for (i = 0; !e && i < count; i++) {
        sysSpuThreadArgument argument = {(u64)(u32)(u64)setup, i, 0, 0};
        e = sysSpuThreadInitialize(&thread, group, i, &image, &attribute, &argument);
    }
    return e ? e : sysSpuThreadGroupStart(group);
}

static void effectsStart(void)
{
    sys_mem_addr_t memory;
    int e;
    char s[80];

    roomLeft = 32 << 20;
    e = sysMemoryAllocate(roomLeft, SYS_MEMORY_PAGE_SIZE_1M, &memory);
    e = e ? e : gcmMapMainMemory((void *)(u64)memory, roomLeft, &roomAt);
    room = memory;
    readyAt = gcmGetLabelAddress(LABEL_READY), doneAt = gcmGetLabelAddress(LABEL_DONE);
    *(volatile u32 *)readyAt = *(volatile u32 *)doneAt = 0;
    setup = (Setup){(u32)(u64)chains, (u32)(u64)&gate, (u32)(u64)readyAt, (u32)(u64)doneAt};
    slotsAt = roomAt, stripsGate.slots = room;
    room += SLOTS * sizeof(Slot), roomAt += SLOTS * sizeof(Slot), roomLeft -= SLOTS * sizeof(Slot);
    shadowMain = room, shadowAt = roomAt;
    room += SHADOW_BYTES, roomAt += SHADOW_BYTES, roomLeft -= SHADOW_BYTES;
    *(volatile u32 *)gcmGetLabelAddress(LABEL_SHADOW) = 0;
    __asm__ volatile("sync");
    sysSpuInitialize(6, 0);
    e = e ? e : startSpus(effects_elf, SPUS, &setup);
    if (!e && !(e = startSpus(strips_elf, 1, &stripsGate))) {
        slots = (Slot *)(u64)stripsGate.slots;
        sides = (Side *)(u64)room, sidesAt = roomAt; /* see strip() in gs.c */
        room += SIDES * sizeof(Side), roomAt += SIDES * sizeof(Side), roomLeft -= SIDES * sizeof(Side);
    }
    effectsOn = e ? -1 : 1;
    write(1, s, sprintf(s, "SPUs: %08x, READY at %08x\n", e, (u32)(u64)readyAt));
}

/* the SPUs stop, and the RSX no longer waits for them */
void effectsEnd(void)
{
    u32 i;
    if (effectsOn > 0) {
        __atomic_store_n(&gate.quit, 1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&stripsGate.quit, 1, __ATOMIC_SEQ_CST); /* after the jobs it has */
        usleep(2000);
        for (i = *(volatile u32 *)doneAt; i != chainSeq; usleep(1000)) {
            *(volatile u32 *)doneAt = ++i;
            __asm__ volatile("sync");
        }
        effectsOn = -1;
    }
}

/* after the RSX has finished the last list */
static void effectsNew(void)
{
    if (!effectsOn) {
        effectsStart();
    }
    for (effectsTime = effectsWorked = 0, effectsTrips = chainSeq - listSeq, effectsSprites = opCount; listSeq != chainSeq; ) {
        effectsTime += chains[++listSeq % CHAINS].ticks / 79800.0f;
        effectsWorked += chains[listSeq % CHAINS].worked / 79800.0f;
    }
    opCount = chainFirst = 0;
    for (int i = 0; i < TARGETS; i++) {
        copies[i].rows = copies[i].changed = 0;
    }
}

static void copyPixels(u32 from, u32 to, int pitch, int rows, int back) /* pitch: in pixels; back: to the RSX's memory */
{
    gcmTransferScale a = {.conversion = GCM_TRANSFER_CONVERSION_TRUNCATE, .format = GCM_TRANSFER_SCALE_FORMAT_A8R8G8B8, .operation = GCM_TRANSFER_OPERATION_SRCCOPY,
                          .clipW = pitch, .clipH = rows, .outW = pitch, .outH = rows, .ratioX = 1 << 20, .ratioY = 1 << 20,
                          .inW = pitch, .inH = rows, .pitch = pitch * 4, .origin = GCM_TRANSFER_ORIGIN_CORNER,
                          .interp = GCM_TRANSFER_INTERPOLATOR_NEAREST, .offset = from};
    gcmTransferSurface b = {.format = GCM_TRANSFER_SURFACE_FORMAT_A8R8G8B8, .pitch = pitch * 4, .offset = to};

    screenRoom();
    rsxSetWaitForIdle(rsx);
    rsxSetTransferScaleMode(rsx, back ? GCM_TRANSFER_MAIN_TO_LOCAL : GCM_TRANSFER_LOCAL_TO_MAIN, GCM_TRANSFER_SURFACE);
    rsxSetTransferScaleSurface(rsx, &a, &b);
}

static void copyPicture(int n, int rows, int back)
{
    copyPixels(back ? copies[n].at : targets[n].at, back ? targets[n].at : copies[n].at, ACROSS(targets[n].wide, targets[n].wide), rows, back);
}

/* before anything else is drawn: the collected sprites, now */
static void effectsFlush(void)
{
    Chain *c;
    int i;

    if (opCount == chainFirst) {
        return;
    }
    c = &chains[++chainSeq % CHAINS];
    *c = (Chain){chainSeq, opCount - chainFirst, (u32)(u64)&ops[chainFirst]};
    __asm__ volatile("sync");
    chainFirst = opCount;
    screenRoom();
    rsxSetWaitForIdle(rsx);
    rsxSetWriteBackendLabel(rsx, LABEL_READY, chainSeq);
    rsxSetWaitLabel(rsx, LABEL_DONE, chainSeq);
    for (i = 0; i < TARGETS; i++) {
        if (copies[i].changed) {
            copyPicture(i, copies[i].changed, 1);
            copies[i].changed = 0;
        }
    }
    screenRoom();
    rsxSetWaitForIdle(rsx);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    rsxFlushBuffer(rsx); /* let it begin */
}

/* the picture in main memory, at least so many lines; whole: about to be drawn over, so not needed */
static int bring(int n, int rows, int whole)
{
    int pitch = ACROSS(targets[n].wide, targets[n].wide) * 4, lines = DOWN(HEIGHT, targets[n].wide), size = (pitch * lines + 127) & ~127;

    if (!copies[n].main) {
        if (size > roomLeft) {
            return 0;
        }
        copies[n].main = room, copies[n].at = roomAt;
        room += size, roomAt += size, roomLeft -= size;
    }
    if (!whole && copies[n].rows < rows) {
        if (copies[n].changed) {
            effectsFlush();
        }
        copyPicture(n, rows, 0);
        copies[n].rows = rows;
    }
    return 1;
}

/* which places of the texture the pixels from..to-1 read, as exact.fp works it out */
static int look(Places *p, int from, int to, float scale, float a, float b, float ta, float tb, int smooth, int repeat, float low, float high, int size, int real)
{
    float step = (tb - ta) / (b - a);
    int i, j, most = 0;

    for (i = from > 8 ? from - 8 : 0; i < to + 8 && i < WIDEST; i++) { /* pixels.h: 8 at a time */
        float at = floorf((ta + ((i + 0.5f) / scale - a) * step) * 16 + 1 / 256.0f) / 16, whole = floorf(at);
        p->w[i] = smooth ? (at - whole) * 16 : 0;
        for (j = 0; j < 2; j++) {
            float r = (whole + 0.5f + j) / size;
            int n;
            r = repeat ? r - floorf(r) : r;
            r = r < low ? low : r > high ? high : r;
            n = r * real;
            n = n < 0 ? 0 : n >= real ? real - 1 : n;
            (j ? p->b : p->a)[i] = n;
            if (i >= from && i < to && n > most) {
                most = n;
            }
        }
    }
    return most + 1;
}


/* takes the sprite that waits, if the SPUs can do it */
static int effectsTake(int first, int textured, int exact, int shadow)
{
    u64 test = reg(TEST), frame = reg(FRAME), box = reg(SCISSOR), clamp = reg(CLAMP), tex0 = reg(TEX0), a = reg(ALPHA);
    int blends = BITS(regs[PRIM], 6, 1), A = BITS(a, 0, 2), B = BITS(a, 2, 2), C = BITS(a, 4, 2), fix = BITS(a, 32, 8), i, whole, fromRows = 0;
    int w = 1 << BITS(tex0, 26, 4), h = 1 << BITS(tex0, 30, 4), psm = BITS(tex0, 20, 6), smooth = BITS(reg(TEX1), 5, 1), wide = BITS(frame, 16, 6) * 64, realH = 0;
    Target *from = targetAt(BITS(tex0, 0, 14), BITS(tex0, 14, 6) * 64), *to;
    float x[2], y[2], sx, sy, ax, ay;
    const Vertex *v = recent;
    Op *op = &ops[opCount];
    static const u8 order[4] = {3, 0, 1, 2};

    if (effectsOn <= 0 || effectsMode != 1 || !textured || !from || !from->live || psm > 1) {
        return 0;
    }
    if (shadow || used - first != 4 || BITS(regs[PRIM], 0, 3) != 6) return 0;
    if ((BITS(test, 16, 1) && BITS(test, 17, 2) != 1) || !BITS(reg(ZBUF), 32, 1)) return 0; /* depth */
    if (BITS(test, 0, 1) && BITS(test, 1, 3) != 1) return 0; /* a test of its own alpha */
    if (psm == 1 && BITS(regs[TEXA], 15, 1)) return 0;
    if (blends && (BITS(a, 6, 2) != 1 || (C == 2 && fix > 128))) return 0;
    if (blends ? !exact : opCount == chainFirst) return 0; /* what needs no exact blend: only in between */
    if (opCount == OPS || !wide || wide > WIDTH || BITS(clamp, 1, 1) || BITS(clamp, 3, 1)) return 0;
    if (runsOver() || (BITS(tex0, 35, 2) > 1 && v[2].color[3])) return 0;
    to = targetAt(BITS(frame, 0, 9) * 32, wide);
    if (!to || to == from) return 0;
    sx = ACROSS(1024, wide) / 1024.0f, sy = DOWN(448, wide) / 448.0f;
    x[0] = (v[0].x + 1) * (WIDTH / 2), x[1] = (v[2].x + 1) * (WIDTH / 2);
    y[0] = (1 - v[0].y) * (HEIGHT / 2), y[1] = (1 - v[2].y) * (HEIGHT / 2);
    if (x[1] <= x[0] || y[1] <= y[0]) return 0;

    memset(op, 0, sizeof *op);
    op->x0 = ceilf(x[0] * sx - 0.5f), op->x1 = ceilf(x[1] * sx - 0.5f);
    op->y0 = ceilf(y[0] * sy - 0.5f), op->y1 = ceilf(y[1] * sy - 0.5f);
    { /* the part that may be drawn */
        int left = ACROSS(BITS(box, 0, 11), wide), top = DOWN(BITS(box, 32, 11), wide), right = ACROSS(BITS(box, 16, 11) + 1, wide), bottom = DOWN(BITS(box, 48, 11) + 1, wide);
        right = right < ACROSS(wide, wide) ? right : ACROSS(wide, wide);
        bottom = bottom < DOWN(HEIGHT, wide) ? bottom : DOWN(HEIGHT, wide);
        op->x0 = op->x0 > left ? op->x0 : left, op->x1 = op->x1 < right ? op->x1 : right;
        op->y0 = op->y0 > top ? op->y0 : top, op->y1 = op->y1 < bottom ? op->y1 : bottom;
    }
    if (op->x0 >= op->x1 || op->y0 >= op->y1) {
        return 1; /* nothing to see */
    }
    {
        int logicalW = w < from->wide ? w : from->wide, logicalH = h < from->height ? h : from->height, s = BITS(clamp, 0, 1), t = BITS(clamp, 2, 1);
        int realW = ACROSS(logicalW, from->wide);
        realH = from->height == SHOWN && from->wide == WIDTH ? logicalH * SHOWN_H / SHOWN : DOWN(logicalH, from->wide);
        if (fine) {
            logicalW = realW, logicalH = realH;
        }
        look(&places[opCount][0], op->x0, op->x1, sx, x[0], x[1], v[0].u, v[2].u, smooth, !s, 0.5f / logicalW, (logicalW - 0.5f) / logicalW, logicalW, realW);
        fromRows = look(&places[opCount][1], op->y0, op->y1, sy, y[0], y[1], v[0].v, v[2].v, smooth, !t, 0.5f / logicalH, (logicalH - 0.5f) / logicalH, logicalH, realH);
        if (!BITS(tex0, 34, 1)) {
            ax = 0, ay = 128;
        } else if (psm == 1) {
            ax = 0, ay = BITS(regs[TEXA], 0, 8);
        } else {
            ax = 128 / 255.0f, ay = 1 / 256.0f;
        }
    }
    for (i = 0; i < 4; i++) {
        op->tint[i] = v[2].color[order[i]];
        op->flags |= op->tint[i] != 128 && i ? TINTED : 0;
        op->keep |= BITS(frame, 32 + 8 * order[i], 8) ? 0xFFu << (24 - 8 * i) : 0;
    }
    for (i = 0; i < 256; i++) {
        int alpha = floorf((i * ax + ay) * op->tint[0] / 128 + 1 / 256.0f);
        alpha = alpha > 255 ? 255 : alpha;
        if (blends && C == 0 && alpha > 128) {
            alpha = 128; /* does not happen with drawn pictures and usual colours */
        }
        alphaPlaces[opCount][i] = alpha << 8 | (alpha > 127 ? 255 : (alpha * 255 + 64) / 128);
    }
    if (blends) {
        op->flags |= BLEND;
        op->source = (A == 0) - (B == 0), op->under = (A == 1) - (B == 1), op->factor = C, op->fix = fix;
    }
    op->flags |= (BITS(test, 14, 1) ? ON_ALPHA : 0) | (BITS(test, 15, 1) ? WANT_ALPHA : 0);
    if (!(op->flags & ON_ALPHA) && !op->keep && op->tint[0] <= 128) {
        int same = op->tint[0] == 128 && !(op->flags & TINTED);
        op->flags |= BITS(tex0, 34, 1) && !psm ? same ? USUAL : PLAIN : same && ay == 128 ? SOLID : 0;
    }
    whole = !blends && !op->keep && !(op->flags & ON_ALPHA) && !op->x0 && op->x1 == ACROSS(wide, wide) && !op->y0;
    op->flags |= whole ? WHOLE : 0;

    mark(0xFE, 0); /* else the copies and the SPUs' time count as the draw before */
    if (!bring(from - targets, fromRows, 0) || !bring(to - targets, op->y1, whole)) return 0;
    drawInto(frame);
    i = to - targets;
    op->to = copies[i].main, op->toPitch = ACROSS(wide, wide) * 4;
    copies[i].rows = whole ? op->y1 : copies[i].rows;
    copies[i].changed = copies[i].changed > op->y1 ? copies[i].changed : op->y1;
    op->from = copies[from - targets].main, op->fromPitch = ACROSS(from->wide, from->wide) * 4;
    op->across = (u32)(u64)&places[opCount][0], op->down = (u32)(u64)&places[opCount][1], op->alphas = (u32)(u64)alphaPlaces[opCount];
    opCount++;
    marked = 0;
    return 1;
}

/* ---- the time of each kind of draw ---- */

enum { FIRST = 16, MARKS = 900 };
static u8 kinds[MARKS + 1];
static int markCount;
static u64 marksAt[MARKS]; /* and when the PPU came there */
static struct { u64 prim, alpha, test, frame, zbuf, tex0, tex1, texa, box; int corners; float x[2], y[2], u[2], v[2]; u8 color[4]; } sprites[MARKS]; /* with ROOMS */

static void mark(int kind, int corners)
{
    if ((effectsMode == 2 || rooms == ROOMS_KINDS) && markCount < MARKS && (!markCount || kinds[markCount - 1] != kind || (rooms && corners))) {
        screenRoom();
        rsxSetWaitForIdle(rsx);
        *rsx->current++ = 0x00041800;
        *rsx->current++ = 0x01000000 | (FIRST + markCount) * 16; /* with the number of pixels that passed the depth test */
        if ((sprites[markCount].corners = corners)) {
            const Vertex *v = recent;
            memcpy(&sprites[markCount].prim, (u64[]){regs[PRIM], reg(ALPHA), reg(TEST), reg(FRAME), reg(ZBUF), reg(TEX0), reg(TEX1), regs[TEXA], reg(SCISSOR)}, 72);
            for (int i = 0; i < 2; i++) {
                sprites[markCount].x[i] = v[2 * i].x, sprites[markCount].y[i] = v[2 * i].y, sprites[markCount].u[i] = v[2 * i].u, sprites[markCount].v[i] = v[2 * i].v;
            }
            memcpy(sprites[markCount].color, v[2].color, 4);
        }
        marksAt[markCount] = ticks();
        kinds[markCount++] = kind;
    }
}

/* of the last list */
static void showKinds(void)
{
    extern int lock_execIcoMisc, stage_no;
    u64 sum[256] = {0}, built[256] = {0};
    u32 pixels[256] = {0};
    int count[256] = {0}, i, n;
    char s[800];

    if (markCount > 1 && lock_execIcoMisc % 80 >= 4) {
        for (i = 0; i + 1 < markCount; i++) {
            if (rooms && sprites[i].corners) { /* one line for each sprite or group of them */
                n = sprintf(s, "SPRITE %d stage %d: %02x %d corners %.3f ms %u pixels, prim %lx alpha %lx test %lx frame %lx zbuf %lx tex0 %lx tex1 %lx texa %lx box %lx, "
                            "%.4f %.4f to %.4f %.4f from %.4f %.4f to %.4f %.4f color %02x%02x%02x%02x\n", lock_execIcoMisc - 1, stage_no, kinds[i], sprites[i].corners,
                            (gcmGetTimeStamp(FIRST + i + 1) - gcmGetTimeStamp(FIRST + i)) / 1e6, gcmGetReportDataAddress(FIRST + i + 1)->value - gcmGetReportDataAddress(FIRST + i)->value,
                            sprites[i].prim, sprites[i].alpha, sprites[i].test, sprites[i].frame, sprites[i].zbuf, sprites[i].tex0, sprites[i].tex1, sprites[i].texa, sprites[i].box,
                            sprites[i].x[0], sprites[i].y[0], sprites[i].x[1], sprites[i].y[1], sprites[i].u[0], sprites[i].v[0], sprites[i].u[1], sprites[i].v[1],
                            sprites[i].color[0], sprites[i].color[1], sprites[i].color[2], sprites[i].color[3]);
                write(1, s, n);
            }
            sum[kinds[i]] += gcmGetTimeStamp(FIRST + i + 1) - gcmGetTimeStamp(FIRST + i), count[kinds[i]]++;
            built[kinds[i]] += marksAt[i + 1] - marksAt[i];
            pixels[kinds[i]] += gcmGetReportDataAddress(FIRST + i + 1)->value - gcmGetReportDataAddress(FIRST + i)->value;
        }
        n = sprintf(s, "KINDS %d stage %d:", lock_execIcoMisc - 1, stage_no);
        for (i = 0; i < 256 && n < 740; i++) {
            if (count[i]) {
                n += sprintf(s + n, " %02x %d %.2f %u", i, count[i], sum[i] / 1e6, pixels[i]);
            }
        }
        write(1, s, n + sprintf(s + n, "\n"));
        n = sprintf(s, "PPU %d:", lock_execIcoMisc - 1); /* ms to make the commands */
        for (i = 0; i < 256 && n < 780; i++) {
            if (count[i]) {
                n += sprintf(s + n, " %02x %.2f", i, built[i] / 79800.0);
            }
        }
        write(1, s, n + sprintf(s + n, "\n"));
    }
    markCount = 0;
}
