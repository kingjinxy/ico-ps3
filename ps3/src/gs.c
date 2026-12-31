/*
 * What the PS2's graphics chip (GS) is told, done by the RSX.
 *
 * The game builds lists of register writes for the GS (DisplayList.c, GifPacket.c). At the end of a frame it sends them here instead: the
 * registers become RSX state, points, lines, triangles and sprites become quads, and pictures sent to the GS's memory become RSX textures when
 * they are first used. Each pixel is worked out in gs.fp.
 *
 * Models (RegistPacket.c) come in the same lists: matrices, lights, the way to draw, then the vertices, which Packet.c made when the stage was
 * loaded. The vertices are copied to the RSX's memory once, and mesh.vp does what the PS2's vector unit (VU1) does with them. Not yet: animated
 * characters (stage 4), and effects that build their vertices anew each frame.
 *
 * Built like screen.c: the PS3 library's headers and 8-byte pointers. Addresses of the game have 4 bytes, here u32.
 */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include <unistd.h>
#include <rsx/rsx.h>
#include "shaders.h"
#include "size.h"
#include "../spu/strips.h"

enum { WIDTH = 512, HEIGHT = 448, SHOWN = 224, TARGETS = 24, VERTICES = 1 << 17, TEXTURES = 1024, MODELS = 1 << 13, MODEL_BYTES = 32 << 20 };
enum { /* registers; those for the second context follow at + 1 */
    PRIM, RGBAQ, ST, UV, XYZF2, XYZ2, TEX0, CLAMP = 8, XYZF3 = 0xC, XYZ3, TEX1 = 0x14, XYOFFSET = 0x18, MIPTBP = 0x34, TEXA = 0x3B, SCISSOR = 0x40, ALPHA = 0x42, COLCLAMP = 0x46,
    TEST = 0x47, PABE = 0x49, FBA = 0x4A, FRAME = 0x4C, ZBUF = 0x4E, BITBLTBUF = 0x50, TRXPOS, TRXREG, TRXDIR
};
/* The PS2 keeps 32 bits of depth. Half of the RSX's range is left over: models reach twice the PS2's greatest number just before the eye. */
#define DEEPEST 8589934592.0f
#define HALVES(x) ((x) >> 32 | (x) << 32) /* the game stores 8-byte numbers with the low half first */
#define BITS(x, at, n) ((u32)((x) >> (at)) & ((1u << (n)) - 1))
#define NOT_YET(what) do { static int said; if (!said++) write(1, "GS, not yet: " what "\n", sizeof "GS, not yet: " what); } while (0)

typedef struct { u32 image, w, h, psm; } Upload;
typedef struct { float x, y, z, u, v; u8 color[4]; float normal[4]; } __attribute__((aligned(8))) ModelVertex; /* 40 bytes */
typedef struct { ModelVertex v; float bones[4]; } __attribute__((aligned(8))) BodyVertex; /* 56 bytes; which bone * 4, its weight, twice */
typedef struct { u32 data, vertices, indices, room, list; int count, prim, perVertex; u8 alpha[2], color[4], colors, old; } Model; /* old: to be made anew; alpha: lowest, highest; color: the first, colors: others too */
typedef struct { u32 page, wide, height, at; int live, under; } Target; /* FRAME's FBP; live: not overwritten by a texture since; under: see runsOver() */
typedef struct { u32 image, palette, sum, look, texa, list; void *pixels; gcmTexture t; u32 evens; u8 alpha[2], (*peaks)[PARTS]; } Texture; /* evens: see even(); list: the last one that used it; alpha: lowest, highest; peaks: the highest in each part, see sprinkle() */

extern gcmContextData *rsx; /* screen.c */
extern void screenRoom(void);
extern void screenWait(void);
extern int sceGsSyncPath(int mode, int timeout);
extern void screenTarget(u32 color, int wide, int height);
extern void screenPart(u32 color, int line, int w, int lines, int full);
extern u32 screenSent, pictureAt, shownAt, depthAt, depthPitch;
extern int depthCulls;

static u64 regs[256];
static Upload uploads[1 << 14]; /* by place in the GS's memory */
static Texture textures[TEXTURES]; /* searched for each draw, so what is large is elsewhere */
static u8 allPeaks[TEXTURES][PARTS][PARTS];
static Texture *lastTexture; /* what texture() found last; NULL: a texture was sent or drawn over since */
static int textureCount;
static Vertex *vertices, corner[3];
enum { PROGRAMS = 25, UNDER = PROGRAMS - 1 };
static u32 verticesAt, programAt[PROGRAMS];
static const float *bones; /* new ones for body.vp */
static int boneCount;
static float solid; /* 0 to 1, for fading */
static float common[16][4]; /* gsb_MakeCommonMatrix */
static unsigned char *const programs[PROGRAMS] = {gs_fp, mesh_fp, fog_fp, exact_fp, nonzero_fp, plain_fp, flat_fp, flatexact_fp, sharpexact_fp,
                                             nothing_fp, color_fp, shadow_fp, count_fp, fogged_fp, dust_fp, layer_fp, depth_fp, paste_fp, halve_fp, quick_fp, quicklayer_fp,
                                             quickeven_fp, quicklayereven_fp, quickfaint_fp, under_fp};
static Target targets[TARGETS], *target; /* where the game draws: 0 the picture, 1 what the TV shows, then others as they come; the one now */
static int marked; /* the stencil is 1 where the picture's alpha is 128 or more */
static float area; /* of the largest sprite that waits, in pixels */
static int alphas; /* of all corners that wait, together */
static Vertex kept[4 * SPRITES]; /* the first corners that wait, again: the RSX's memory is slow to read */
static float shade[4] = {0, 0, WIDTH, HEIGHT}; /* where Shadow.c's own picture can have a shadow: left, top, right, bottom */
#ifndef COUNT
#define COUNT 1 /* 0: the way before, two rounds that add and take off colours; to compare */
#endif
static int counting; /* the stencil counts for Shadow.c: 1 cleared, 2 has counted */
static struct { gcmTexture t; u8 color[4]; } shadows[3]; /* Shadow.c's three sizes, drawn together when the last comes, see shadow.fp */
static int shadowCount;
static u32 depthCopy; /* where the GS's memory has a copy of the depth */
static int used, drawn, corners;
enum { SIDES = 3 << 15 };
typedef struct { float x, y, z; } Side; /* a corner of a shadow volume's triangles */
static Side *sides; /* in main memory, which is quicker to write; NULL: none. The ones that count down are stored from the end. */
static u32 sidesAt;
static int sidesUsed, sidesDrawn, backs, backsDrawn;
float owed; /* by how much the picture is brighter than the PS2's, of 255, as pastes() are rounded less often; screenShrink() takes it off */
static int seenW, seenH; /* the size of the texture now, in the game's pixels */
static int fine; /* what waits in vertices[] reads a larger picture by its own pixels, not the game's, see layer() */
static u32 glowed; /* the last list with a glow (staticBlur.c), which starts at 0x180 */
static int sprinkled; /* the last draw was dust, and its alphas became 0 first */
static u32 largeAt; /* for enlarged() */
static u32 spare[12]; /* for whole pictures, taken before the textures fill the memory */
static Model models[MODELS]; /* by address of the vertices */
static u8 *modelBytes;
static u32 modelBytesAt, modelUsed;
static int modelCount, modelProgram, numbersNew; /* the RSX's vertex program now: 0 quad.vp, 1 mesh.vp, 2 body.vp, 3 quad.vp with exact.fp, 4 with flat.fp, 5 with flatexact.fp, 6 with sharpexact.fp, 7 with nothing.fp, 8 with color.fp, 9 with shadow.fp, 11 with fogged.fp, 15 with paste.fp, 16 with halve.fp, 17 mesh.vp with quick.fp, 18 with quicklayer.fp, 19 body.vp with quick.fp, 20 to 22 the same with quickeven.fp and quicklayereven.fp, 23 mesh.vp with quickfaint.fp; does it need numbers[]? */
static float numbers[27][4] = {[20] = {0.5f - 2048, 0.5f - 2048}, [21] = {2.0f / WIDTH, -2.0f / HEIGHT, 16 / DEEPEST, 1 / 255.0f},
                               [25] = {16, 1 / 16.0f, 255, 0.5f}, [26] = {0.125f, 0.25f, 2, 0}}; /* for mesh.vp */

static inline u64 reg(int r) { return regs[r + BITS(regs[PRIM], 9, 1)]; }

/* what the last list made the PPU do, for tests/console.c; times in ticks of the time base */
struct { u64 wait, textureTime, modelTime; u32 textures, bytes, thrown, models; } gsWork;
static inline u64 ticks(void)
{
    u64 t;
    __asm__ __volatile__("mftb %0" : "=r"(t));
    return t;
}

/* ---- textures ---- */

/* 4 bytes in memory: red, green, blue, alpha */
static inline u32 argb(u32 rgba) { return rgba >> 8 | rgba << 24; }

static u8 seenAlpha[2]; /* the lowest and highest alpha in the texture that texture() gave last */
static u8 (*seenPeaks)[PARTS]; /* and its Texture.peaks; NULL: not known */

static inline void widen(u8 *range, u32 a)
{
    range[0] = a < range[0] ? a : range[0];
    range[1] = a > range[1] ? a : range[1];
}

static inline u32 color16(const u8 *p, u64 texa)
{
    u32 c = p[0] | p[1] << 8, a = c >> 15 ? BITS(texa, 32, 8) : !c && BITS(texa, 15, 1) ? 0 : BITS(texa, 0, 8);
    return a << 24 | (c & 31) << 19 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 3;
}

/* the palette's colours; are all of them grey, with one alpha? */
static int decode(u32 *colors, u64 tex0, u32 palette)
{
    int i, n = BITS(tex0, 20, 6) == 0x14 ? 16 : 256, grey = 1;

    for (i = 0; i < n; i++) {
        int at = n == 16 ? i + BITS(tex0, 56, 5) * 16 : (i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1;
        colors[i] = BITS(tex0, 51, 4) ? color16((u8 *)(u64)palette + 2 * at, regs[TEXA]) : argb(((u32 *)(u64)palette)[at]);
        grey &= colors[i] == (colors[0] & 0xFF000000) + (colors[i] & 255) * 0x010101;
    }
    return grey;
}

/* bytes: one for each pixel, all its colours; sums: of red, green, blue where it is not see-through, and of how many pixels */
static void convert(u32 *out, int w, int h, const Upload *up, u64 tex0, const u32 *colors, int bytes, u8 *alpha, u8 (*peaks)[PARTS], u32 *sums)
{
    const u8 *in = (u8 *)(u64)up->image;
    int x, y, i, psm = BITS(tex0, 20, 6), partW = w > PARTS ? w / PARTS : 1, partH = h > PARTS ? h / PARTS : 1;
    u32 across = 0, down = 0, bit, atX, atY; /* which bits of a pixel's place in the RSX's order are x's and y's: in turns, then the longer side's */

    for (i = bit = 1; i < w || i < h; i <<= 1) {
        if (i < w) {
            across |= bit, bit <<= 1;
        }
        if (i < h) {
            down |= bit, bit <<= 1;
        }
    }
    if (up->w < w || up->h < h) { /* the rest stays 0 */
        widen(alpha, 0);
    }
    for (y = atY = 0; y < h && y < up->h; y++, atY = (atY - down) & down) {
        u32 highest = 0;
        u64 line = 0; /* 3 sums of 18 bits, 10 for how many */
        for (x = atX = 0; x < w && x < up->w; x++, atX = (atX - across) & across) {
            i = y * up->w + x;
            u32 color = psm == 0x14 ? colors[in[i >> 1] >> (i & 1) * 4 & 15] : psm == 0x13 ? colors[in[i]] : psm == 0 ? argb(((u32 *)in)[i])
                      : psm == 1 ? BITS(regs[TEXA], 0, 8) << 24 | in[3 * i] << 16 | in[3 * i + 1] << 8 | in[3 * i + 2]
                                 : color16(in + 2 * i, regs[TEXA]);
            if (bytes) {
                ((u8 *)out)[atY | atX] = color;
            } else {
                out[atY | atX] = color;
            }
            widen(alpha, color >> 24);
            if (sums && color >> 24 > 96) {
                line += (u64)(color >> 16 & 255) << 46 | (u64)(color >> 8 & 255) << 28 | (color & 255) << 10 | 1;
            }
            highest = color >> 24 > highest ? color >> 24 : highest;
            if (peaks && ((x + 1) % partW == 0 || x + 1 == (int)up->w)) {
                u8 *peak = &peaks[y / partH][x / partW];
                *peak = highest > *peak ? highest : *peak, highest = 0;
            }
        }
        if (sums) {
            sums[0] += line >> 46, sums[1] += BITS(line, 28, 18), sums[2] += BITS(line, 10, 18), sums[3] += BITS(line, 0, 10);
        }
    }
}

/* Larger pictures show finer sizes of a texture than the PS2 at the same distance, and in some textures one size is darker than the next. So that each
 * distance is as bright as on the PS2: the number a colour is multiplied by there, * 128, for quickeven.fp. sums: from convert(), for each size;
 * between: the sizes are mixed, not the nearest taken. Is there a difference that can be seen? */
enum { EVENS = 64 };
#define FINER log2f((float)PICTURE_H / HEIGHT) /* by how many sizes */

static float bright(u32 (*sums)[4], int color, int levels, int between, float size)
{
    int low;
    size = size < 0 ? 0 : size > levels - 1 ? levels - 1 : size;
    low = between ? size : size + 0.5f;
    float at = (float)sums[low][color] / sums[low][3];
    return between && low < levels - 1 ? at + ((float)sums[low + 1][color] / sums[low + 1][3] - at) * (size - low) : at;
}

static int even(u32 *out, u32 (*sums)[4], int levels, int between)
{
    int i, j, seen = 0;

    for (i = 0; i < levels; i++) {
        if (!sums[i][3]) {
            return 0;
        }
    }
    for (i = 0; i < EVENS; i++) {
        float size = (3 + FINER) * i / (EVENS - 1) - FINER;
        u32 color = 128;
        for (j = 0; j < 3; j++) {
            int times = 128 * (bright(sums, j, levels, between, size + FINER) + 0.5f) / (bright(sums, j, levels, between, size) + 0.5f) + 0.5f;
            seen |= times < 126 || times > 130;
            color = color << 8 | (times > 255 ? 255 : times);
        }
        out[i] = color;
    }
    return seen;
}

/* the picture at this address is a new one (Texture.c) */
void gsForget(u32 image)
{
    int i;
    sceGsSyncPath(0, 0);
    for (i = 0; i < textureCount; i++) {
        if (textures[i].image == image + 32) { /* the pixels come after two quadwords of commands */
            textures[i].image = 0; /* its memory is used again by the next of the same size */
        }
    }
}

static void mode(int model);
static gcmTexture *fog(u64 tex0, gcmTexture **with);
static gcmTexture plainTexture(int w, int h, u32 at);
static void setTexture(int unit, gcmTexture *t);
static void redraw(int program, gcmTexture *from, gcmTexture *palette, gcmTexture *to);
static gcmTexture large(int h);

/* the target at this place in the GS's memory (in 256 bytes) with lines this wide */
static Target *targetAt(u32 place, u32 wide)
{
    int i;
    for (i = 0; i < TARGETS && targets[i].at; i++) {
        if (targets[i].page * 32 == place && targets[i].wide == wide) {
            return &targets[i];
        }
    }
    return NULL;
}

/* something else is stored there now */
static void overwritten(u32 place)
{
    int i;
    for (i = 0; i < TARGETS && targets[i].at; i++) {
        if (targets[i].page * 32 == place) {
            targets[i].live = 0;
        }
    }
}

static void aim(Target *t)
{
    if (t != target) {
        screenRoom();
        rsxSetWaitForIdle(rsx);
        screenTarget(t->at, t->wide, HEIGHT);
        target = t;
    }
}

/* the game draws here now: a new target if need be; a texture in the same place is gone, and a target with other lines too */
static Target *drawInto(u64 frame)
{
    u32 page = BITS(frame, 0, 9), wide = BITS(frame, 16, 6) * 64;
    Target *t = targetAt(page * 32, wide);

    if (!wide) { /* the RSX would stop for good */
        NOT_YET("a picture without width: probably a list read wrongly");
        return NULL;
    }
    if (!t) {
        for (t = targets; t->at; t++) {
            if (t == &targets[TARGETS - 1]) {
                NOT_YET("more than 24 targets");
                return NULL;
            }
        }
        *t = (Target){page, wide, HEIGHT};
        t->at = wide == WIDTH ? large(HEIGHT).offset : 0;
        if (!t->at) {
            void *p = rsxMemalign(128, ACROSS(wide, wide) * DOWN(HEIGHT, wide) * 4);
            if (!p) {
                NOT_YET("no memory for another target");
                return NULL;
            }
            rsxAddressToOffset(p, &t->at);
        }
    }
    overwritten(page * 32);
    t->live = 1;
    if (uploads[page * 32].image) {
        uploads[page * 32].image = 0;
        lastTexture = NULL;
    }
    return t;
}

enum { GREY = GCM_TEXTURE_REMAP_MODE(GCM_TEXTURE_REMAP_ORDER_XYXY, GCM_TEXTURE_REMAP_COLOR_B, GCM_TEXTURE_REMAP_COLOR_B, GCM_TEXTURE_REMAP_COLOR_B, GCM_TEXTURE_REMAP_COLOR_B,
                                     GCM_TEXTURE_REMAP_TYPE_ONE, GCM_TEXTURE_REMAP_TYPE_REMAP, GCM_TEXTURE_REMAP_TYPE_REMAP, GCM_TEXTURE_REMAP_TYPE_REMAP) }; /* all colours from the byte */

static gcmTexture *texture(u64 tex0)
{
    static gcmTexture drawnTexture;
    Target *from = targetAt(BITS(tex0, 0, 14), BITS(tex0, 14, 6) * 64);
    Upload *up = &uploads[BITS(tex0, 0, 14)];
    int w = 1 << BITS(tex0, 26, 4), h = 1 << BITS(tex0, 30, 4), psm = BITS(tex0, 20, 6), i, old = -1, levels = 1, size = w * h, bytes;
    static u32 colors[256];
    static u64 lastRegs[4];
    u64 now[4] = {tex0, reg(TEX1), reg(MIPTBP), regs[TEXA]};
    Upload *smaller[4] = {up};
    u32 palette = psm == 0x13 || psm == 0x14 ? uploads[BITS(tex0, 37, 14)].image : 0, sum = 0, look = BITS(tex0, 20, 14) | BITS(tex0, 51, 10) << 14;
    Texture *t;

    seenW = w, seenH = h;
    seenAlpha[0] = 0, seenAlpha[1] = 255, seenPeaks = NULL;
    if (psm == 0x1B && depthCopy && BITS(tex0, 0, 14) == depthCopy) {
        seenW = WIDTH, seenH = 512;
        return fog(tex0, NULL);
    }
    if (from && from->live && psm < 2) {
        screenRoom();
        rsxSetWaitForIdle(rsx);
        rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
        drawnTexture = plainTexture(ACROSS(from->wide, from->wide), DOWN(from->height, from->wide), from->at);
        if (psm && BITS(regs[TEXA], 15, 1)) { /* no alpha where the colour is 0 */
            static gcmTexture result;
            if (!result.offset) {
                result = large(HEIGHT);
            }
            if (from->wide != WIDTH || BITS(regs[TEXA], 0, 8) != 128) {
                NOT_YET("another drawn texture whose alpha depends on its colour");
            }
            if (counting == 2 && from->page == 0x142) {
                drawnTexture = plainTexture(WIDTH, HEIGHT, depthAt + SMALLER * DEPTH_H * depthPitch);
                drawnTexture.pitch = depthPitch;
                result.pitch = WIDTH * 4;
                redraw(12, &drawnTexture, NULL, &result);
                result.pitch = PICTURE_W * 4;
                seenW = w < WIDTH ? w : WIDTH, seenH = h < HEIGHT ? h : HEIGHT;
                drawnTexture = plainTexture(WIDTH, seenH, result.offset);
                drawnTexture.width = seenW;
                return &drawnTexture;
            } else {
                redraw(from->under ? UNDER : 4, &drawnTexture, NULL, &result);
            }
            drawnTexture = result;
        }
        seenW = w < from->wide ? w : from->wide;
        seenH = h < from->height ? h : from->height;
        drawnTexture.width = ACROSS(seenW, from->wide);
        drawnTexture.height = from->height == SHOWN && from->wide == WIDTH ? seenH * SHOWN_H / SHOWN : DOWN(seenH, from->wide);
        return &drawnTexture;
    }
    if (!up->image || up->psm != psm || (psm > 2 && !palette)) {
        NOT_YET("a texture that was drawn, or stored in another way");
        return NULL;
    }
    if ((t = lastTexture) && t->list == screenSent && t->image == up->image && !memcmp(lastRegs, now, sizeof now)) { /* most models have the one before's */
        memcpy(seenAlpha, t->alpha, 2), seenPeaks = t->peaks;
        return &t->t;
    }
    memcpy(lastRegs, now, sizeof now), lastTexture = NULL;
    if (BITS(reg(TEX1), 6, 3) > 1) { /* smaller sizes for the distance */
        for (; levels <= BITS(reg(TEX1), 2, 3) && levels < 4; levels++) {
            smaller[levels] = &uploads[BITS(reg(MIPTBP), 20 * (levels - 1), 14)];
            /* When the game leaves out a texture's largest size to save memory, it can ask for smaller sizes without saying where they are
             * (tex_setTexReg: no MIPTBP for one level). The PS2 then shows parts of the texture before it in the distance; here, only the first size. */
            if (!smaller[levels]->image || smaller[levels]->psm != psm || smaller[levels]->w != w >> levels || smaller[levels]->h != h >> levels) {
                break;
            }
            size += (w >> levels ? w >> levels : 1) * (h >> levels ? h >> levels : 1);
        }
        if (BITS(reg(TEX1), 2, 3) > 3) {
            NOT_YET("more than 4 sizes of a texture");
        }
    }
    look |= levels << 24;
    for (i = 0; palette && i < uploads[BITS(tex0, 37, 14)].w * uploads[BITS(tex0, 37, 14)].h; i++) {
        sum = (sum << 5 | sum >> 27) * 0x9E3779B1 + ((u32 *)(u64)palette)[BITS(tex0, 51, 4) ? i / 2 : i]; /* palettes can move */
    }
    for (i = 0; i < textureCount; i++) {
        t = &textures[i];
        if (t->image == up->image && t->palette == palette && t->look == look && t->sum == sum && (!psm || t->texa == (u32)(regs[TEXA] ^ regs[TEXA] >> 32))) {
            t->list = screenSent;
            lastTexture = t;
            memcpy(seenAlpha, t->alpha, 2), seenPeaks = t->peaks;
            return &t->t;
        }
    }
    /* a grey texture with one alpha: a byte for each pixel is a quarter for the RSX to read; draw() gives the alpha */
    bytes = palette && decode(colors, tex0, palette) && levels == 1 && up->w >= w && up->h >= h;
    for (i = 0; i < textureCount; i++) {
        t = &textures[i];
        if (!t->image && t->t.width == w && t->t.height == h && t->t.mipmap == levels && (t->t.remap == GREY) == bytes) {
            old = i;
        }
    }
    size = bytes ? size : 4 * size;
    int evensFrom = (size + 127) & -128;
    size = SMALLER && levels > 1 ? evensFrom + 4 * EVENS : size;
    t = &textures[old < 0 ? textureCount : old];
    if (old < 0) {
        void *pixels = textureCount < TEXTURES ? rsxMemalign(128, size) : NULL;
        while (!pixels) { /* full: without the one not used for longest; the RSX is done with all but this list's */
            for (i = 0, t = textures; i < textureCount; i++) {
                if (textures[i].list < t->list) {
                    t = &textures[i];
                }
            }
            if (!textureCount || t->list == screenSent) {
                NOT_YET("more textures in one picture than the RSX's memory holds");
                return NULL;
            }
            rsxFree(t->pixels);
            gsWork.thrown++;
            Texture away = *t;
            *t = textures[--textureCount];
            t = &textures[textureCount], *t = away; /* its peaks[] are free */
            pixels = rsxMemalign(128, size);
        }
        t->pixels = pixels;
        t->peaks = t->peaks ? t->peaks : allPeaks[textureCount];
        textureCount++;
        rsxAddressToOffset(t->pixels, (u32 *)&i);
        t->t = plainTexture(w, h, i);
        t->t.format = 0x80 | (bytes ? GCM_TEXTURE_FORMAT_B8 : GCM_TEXTURE_FORMAT_A8R8G8B8) | GCM_TEXTURE_FORMAT_SWZ;
        t->t.remap = bytes ? GREY : t->t.remap;
        t->t.pitch = 0;
        t->t.mipmap = levels;
    }
    t->list = screenSent;
    t->image = up->image, t->palette = palette, t->sum = sum, t->look = look, t->texa = regs[TEXA] ^ regs[TEXA] >> 32;
    u64 began = ticks();
    memset(t->pixels, 0, size);
    gsWork.bytes += size;
    t->alpha[0] = 255, t->alpha[1] = 0;
    memset(t->peaks, 0, PARTS * PARTS);
    lastTexture = t;
    u32 sums[4][4] = {{0}};
    for (i = size = 0; i < levels; i++) {
        int wide = w >> i ? w >> i : 1, high = h >> i ? h >> i : 1;
        convert((u32 *)t->pixels + size, wide, high, smaller[i], tex0, colors, bytes, t->alpha, i ? NULL : t->peaks, SMALLER && levels > 1 ? sums[i] : NULL);
        size += wide * high;
    }
    t->evens = SMALLER && levels > 1 && even((u32 *)((u8 *)t->pixels + evensFrom), sums, levels, BITS(reg(TEX1), 6, 1)) ? t->t.offset + evensFrom : 0;
    gsWork.textureTime += ticks() - began, gsWork.textures++;
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    memcpy(seenAlpha, t->alpha, 2), seenPeaks = t->peaks;
    return &t->t;
}

/* ---- drawing ---- */

/* Shadow.c counts sides: +4 for the front, 252 for the back, which is -4 as the PS2 then lets colours run over 255. The RSX's colours cannot, but its
 * stencil can: it counts each side as 1, and count.fp makes the picture of it when it is read. Without a cleared stencil (counting 0) add() makes such
 * a colour positive and its alpha 0, and draw() takes those off in a second round; there a count below 0 is lost.
 * The dark spheres (darkVolume.c) count in another picture with three colours at once, and always below 0. So the other way round: the picture holds how
 * much was taken off (Target's under), at most 255, and under.fp makes the PS2's colours of it when it is read. */
static inline int runsOver(void)
{
    return !(regs[COLCLAMP] & 1) && BITS(regs[PRIM], 4, 3) == 4 && BITS(reg(ALPHA), 0, 8) == 0x68;
}

/* only a shadow's sides, in the stencil */
static inline int counted(void)
{
    return counting && runsOver() && BITS(reg(FRAME), 0, 9) == 0x142;
}

/* a rectangle without texture that is blended so that only its own colour counts: (Cs - Cd) * 128 / 128 + Cd */
static int replaces(void)
{
    return !BITS(regs[PRIM], 4, 1) && BITS(reg(ALPHA), 0, 8) == 0x64 && BITS(reg(ALPHA), 32, 8) == 128 && !BITS(reg(TEST), 14, 1);
}

/* one colour over the picture, larger than on the PS2: the RSX blends it, and what the PS2 loses by rounding down is taken off in the last step */
static int hazes(void)
{
    return SMALLER && !BITS(regs[PRIM], 4, 1) && BITS(regs[PRIM], 6, 1) && BITS(regs[PRIM], 0, 3) == 6 && BITS(reg(ALPHA), 0, 8) == 0x44 && !BITS(reg(TEST), 14, 1);
}

/* must exact.fp do the blend? What the RSX cannot do, and large sprites that mix with the picture: there its rounding would show */
static int exactly(int model)
{
    u64 a = reg(ALPHA);
    int mixes = BITS(a, 0, 2) == 1 || BITS(a, 2, 2) == 1;

    return !model && !replaces() && !hazes() && BITS(regs[PRIM], 6, 1) && BITS(a, 6, 2) == 1 && BITS(regs[PRIM], 0, 3) == 6
        && (BITS(reg(TEST), 14, 1) || BITS(a, 4, 2) == 1 || (mixes && area > WIDTH * HEIGHT / 8));
}

/* does the alpha test tell the pixels of a model (or of sprites: NULL) apart? 1: all pass, or passing changes nothing; -1: none pass; 0: it may */
static int evenAlpha(const Model *model, int textured, int depthOn)
{
    u64 test = reg(TEST), tex0 = reg(TEX0);
    int least = BITS(test, 4, 8) + (BITS(test, 1, 3) == 6), low = 128, high = 128, from, to; /* 6: more than, as nearly all of the game's textures ask for; 5: at least */

    if (!depthOn && BITS(test, 12, 2) == 1) { /* those that fail only leave out the depth */
        return 1;
    }
    if (!model || (BITS(test, 1, 3) != 5 && BITS(test, 1, 3) != 6)) {
        return 0;
    }
    from = model->alpha[0], to = model->alpha[1];
    if (model->perVertex >= 5) { /* as body.vp makes it */
        from = numbers[24][1] ? 128 : from * numbers[24][0], to = numbers[24][1] ? 128 : to * numbers[24][0];
    }
    if (textured && BITS(tex0, 34, 1)) {
        low = seenAlpha[0], high = seenAlpha[1];
    }
    /* as mesh.fp multiplies them, and one more or less for what the RSX rounds in between */
    low = (low ? low - 1 : 0) * (from ? from - 1 : 0) / 128 - 1;
    high = (high + 1) * (to + 1) / 128 + 1;
    return low >= least ? 1 : high < least ? -1 : 0;
}

/* the blend (A - B) * C + D, as this pixel * factor + the picture's * the RSX's own factor; the first is done in gs.fp */
static void blend(float *factor, int exact)
{
    static gcmTexture under;
    u64 a = reg(ALPHA), test = reg(TEST);
    int A = BITS(a, 0, 2), B = BITS(a, 2, 2), C = BITS(a, 4, 2), D = BITS(a, 6, 2), fix = BITS(a, 32, 8);
    int src = (A == 0) - (B == 0), dst = (A == 1) - (B == 1), into;
    u32 one = fix > 127 ? 255 : (fix * 255 + 64) / 128;

    int blends = BITS(regs[PRIM], 6, 1) && !(BITS(regs[PRIM], 0, 3) == 6 && replaces());

    factor[0] = 0, factor[1] = 128;
    rsxSetBlendEnable(rsx, blends);
    if (!blends) {
        return;
    }
    if (regs[PABE] & 1) {
        NOT_YET("blending by pixel (PABE)");
    }
    if (exact) {
        float place[4] = {src, dst, 0, 0}, flags[4] = {BITS(test, 14, 1), BITS(test, 15, 1), C == 1, 0};

        if (!under.offset) {
            under = large(HEIGHT);
        }
        factor[0] = C == 0, factor[1] = C == 2 ? fix : 0;
        rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX7, place);
        rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_COLOR0, flags);
        rsxSetWaitForIdle(rsx);
        under.width = ACROSS(WIDTH, target->wide), under.height = DOWN(HEIGHT, target->wide);
        { /* PSL1GHT's rsxSetTransferImage() does the same with a format without alpha: on the console every alpha is 255 then */
            int across = ACROSS(target->wide, target->wide), down = DOWN(HEIGHT, target->wide);
            gcmTransferScale a = {.conversion = GCM_TRANSFER_CONVERSION_TRUNCATE, .format = GCM_TRANSFER_SCALE_FORMAT_A8R8G8B8, .operation = GCM_TRANSFER_OPERATION_SRCCOPY,
                                  .clipW = across, .clipH = down, .outW = across, .outH = down, .ratioX = 1 << 20, .ratioY = 1 << 20,
                                  .inW = across, .inH = down, .pitch = across * 4, .origin = GCM_TRANSFER_ORIGIN_CORNER,
                                  .interp = GCM_TRANSFER_INTERPOLATOR_NEAREST, .offset = target->at};
            gcmTransferSurface b = {.format = GCM_TRANSFER_SURFACE_FORMAT_A8R8G8B8, .pitch = PICTURE_W * 4, .offset = under.offset};
            rsxSetTransferScaleMode(rsx, GCM_TRANSFER_LOCAL_TO_LOCAL, GCM_TRANSFER_SURFACE);
            rsxSetTransferScaleSurface(rsx, &a, &b);
        }
        rsxSetWaitForIdle(rsx);
        rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
        setTexture(1, &under);
        rsxSetBlendEnable(rsx, GCM_FALSE);
        return;
    }
    if (C == 1) {
        NOT_YET("blending by the picture's alpha");
    }
    factor[0] = C == 0 ? src : 0;
    factor[1] = (C == 0 ? 0 : src * fix) + (D == 0) * 128;
    if (src < 0 && D != 0) { /* taken from the picture */
        factor[0] = -factor[0], factor[1] = -factor[1];
    }
    if (dst > 0 && D == 1) {
        NOT_YET("blending that brightens the picture");
    }
    into = dst == 0 ? (D == 1 ? GCM_ONE : GCM_ZERO) : dst < 0 ? (C ? GCM_ONE_MINUS_CONSTANT_ALPHA : GCM_ONE_MINUS_SRC_ALPHA)
                                                               : (C ? GCM_CONSTANT_ALPHA : GCM_SRC_ALPHA);
    rsxSetBlendColor(rsx, one << 24 | one << 16 | one << 8 | one, 0);
    rsxSetBlendFunc(rsx, GCM_ONE, into, GCM_ONE, regs[FBA] & 1 ? GCM_ONE : GCM_ZERO); /* FBA: see draw(); added to what is there, a wall's 127 or more */
    rsxSetBlendEquation(rsx, src < 0 && D != 0 ? GCM_FUNC_REVERSE_SUBTRACT : GCM_FUNC_ADD, GCM_FUNC_ADD);
}

enum { LAYER = 13, PASTE = 15, HALVE, QUICK, QUICKLAYER, QUICKBODY, QUICKEVEN, QUICKFAINT = QUICKEVEN + 3 }; /* QUICKEVEN: the three before it, with the colours of even(). quickfaint.fp for QUICKLAYER. layer.fp: programs[LAYER + 2]; paste.fp, halve.fp, quick.fp, quicklayer.fp; quick.fp for characters */

static void mode(int model)
{
    rsxVertexProgram *vp = model == 2 || model == QUICKBODY || model == QUICKEVEN + 2 ? (rsxVertexProgram *)body_vp : model == 1 || model == LAYER || model >= QUICK ? (rsxVertexProgram *)mesh_vp : (rsxVertexProgram *)quad_vp;
    int pixels = model == QUICKFAINT ? 23 : model >= QUICKEVEN ? 21 + (model == QUICKEVEN + 1) : model == QUICKBODY ? QUICK + 2 : model > 3 ? model + 2 : model == 3 ? 3 : !!model;
    void *code;
    u32 bytes;

    rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)programs[pixels], programAt[pixels], GCM_LOCATION_RSX);
    modelProgram = model;
    rsxVertexProgramGetUCode(vp, &code, &bytes);
    rsxLoadVertexProgram(rsx, vp, code);
    if (model != 2 && model != QUICKBODY && model != QUICKEVEN + 2) {
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX7, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    }
    if (model == 1 || model == 2 || model == LAYER || model >= QUICK) {
        return; /* the vertices are set for each model */
    }
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, verticesAt, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_NORMAL, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0, 0, verticesAt + 12, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX1, 0, verticesAt + 24, sizeof(Vertex), 4, GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_RSX);
}

static void setTexture(int unit, gcmTexture *t)
{
    rsxLoadTexture(rsx, unit, t);
    rsxTextureControl(rsx, unit, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
    rsxTextureFilter(rsx, unit, 0, GCM_TEXTURE_NEAREST, GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
    rsxTextureWrapMode(rsx, unit, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

static gcmTexture plainTexture(int w, int h, u32 at)
{
    return (gcmTexture){.format = 0x80 | GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN, .mipmap = 1, .dimension = GCM_TEXTURE_DIMS_2D, /* 0x80: PSL1GHT leaves it out */
                        .remap = 0xaae4, .width = w, .height = h, .depth = 1, .location = GCM_LOCATION_RSX, .pitch = w * 4, .offset = at}; /* each colour from itself */
}

/* a texture drawn anew, pixel by pixel, with another program of programs[] */
static void redraw(int program, gcmTexture *from, gcmTexture *palette, gcmTexture *to)
{
    static Vertex *v;
    static u32 vAt;
    float c[2][4] = {{255, 0.5f, 1 / 65536.0f, 1 / 256.0f}, {-110, 1 + 1 / 262144.0f, 0.5f / 256, 1 / 64.0f}};
    int i, j;

    if (!v) {
        v = rsxMemalign(128, 4 * sizeof *v);
        rsxAddressToOffset(v, &vAt);
        for (i = 0; i < 4; i++) {
            int x = i == 1 || i == 2, y = i >= 2;
            union { Vertex v; u64 parts[4]; } new = {{2 * x - 1, 1 - 2 * y, 0, x, y, 1}};
            for (j = 0; j < 4; j++) {
                ((volatile u64 *)&v[i])[j] = new.parts[j];
            }
        }
    }
    screenRoom();
    rsxSetWaitForIdle(rsx);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    if (program == 12 || program == 16) {
        screenPart(to->offset, to->pitch, WIDTH, HEIGHT, WIDTH);
    } else {
        screenTarget(to->offset, WIDTH, HEIGHT);
    }
    mode(0);
    rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)programs[program], programAt[program], GCM_LOCATION_RSX);
    setTexture(0, from);
    if (palette) {
        setTexture(1, palette);
    }
    rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX2, c[0]);
    rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX3, c[1]);
    rsxSetDepthTestEnable(rsx, GCM_FALSE);
    rsxSetZCullEnable(rsx, GCM_FALSE, GCM_FALSE);
    rsxSetDepthWriteEnable(rsx, GCM_FALSE);
    rsxSetBlendEnable(rsx, GCM_FALSE);
    rsxSetAlphaTestEnable(rsx, GCM_FALSE);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, vAt, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0, 0, vAt + 12, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    if (program == 5) { /* only marks: the stencil becomes 1 where alpha is 128 or more */
        if (counting == 2) {
            NOT_YET("shadows and the picture's alpha in the stencil at once");
        }
        counting = 0;
        rsxSetStencilMask(rsx, 255);
        rsxClearSurface(rsx, GCM_CLEAR_S);
        rsxSetColorMask(rsx, 0);
        rsxSetAlphaTestEnable(rsx, GCM_TRUE);
        rsxSetAlphaFunc(rsx, GCM_EQUAL, 255);
        rsxSetStencilTestEnable(rsx, GCM_TRUE);
        rsxSetStencilMask(rsx, 1);
        rsxSetStencilFunc(rsx, GCM_ALWAYS, 1, 1);
        rsxSetStencilOp(rsx, GCM_KEEP, GCM_KEEP, GCM_REPLACE);
    }
    rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, 0, 4);
    rsxSetWaitForIdle(rsx);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    screenRoom();
    screenTarget(target->at, target->wide, HEIGHT);
    mode(0);
    rsxTextureControl(rsx, 1, GCM_FALSE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
}

/* a new texture as large as the picture */
static gcmTexture large(int h)
{
    static int taken;
    if (taken == 12) {
        NOT_YET("more than 12 whole pictures");
        taken = 11; /* wrong, but in memory that is ours */
    }
    return plainTexture(PICTURE_W, DOWN(h, WIDTH), spare[taken++]);
}

/* ZFog.c reads the depth as a picture with palette; made here as a picture of its own, or with: the depth itself and its colours, for fogged.fp */
static gcmTexture *fog(u64 tex0, gcmTexture **with)
{
    static gcmTexture result, palette, depth;
    static u32 *colors;
    Upload *up = &uploads[BITS(tex0, 37, 14)];
    int i;

    if (!up->image) {
        return NULL;
    }
    if (!colors) {
        u32 at;
        result = large(512);
        colors = rsxMemalign(128, 1024);
        rsxAddressToOffset(colors, &at);
        palette = plainTexture(256, 1, at);
        depth = plainTexture(PICTURE_W, PICTURE_H, depthAt);
        depth.pitch = depthPitch;
    }
    for (i = 0; i < 256; i++) {
        u32 c = ((u32 *)(u64)up->image)[(i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1]; /* a number made by the game, not bytes from the disc */
        colors[i] = (c & 0xFF00FF00) | (c & 0xFF) << 16 | (c >> 16 & 0xFF);
    }
    if (with) {
        *with = &palette;
        return &depth;
    }
    redraw(2, &depth, &palette, &result);
    return &result;
}

/* tests/console.c draws a frame several times to see what see-through models (mist) cost, each time with one thing changed; 0 always else.
 * CLEAR: pixels with alpha 0 count too, ALL: hidden ones as well, NEVER: every pixel fails the depth test, NOTHING: a program that reads no texture */
enum { ROOMS_KINDS = 1, ROOMS_PLAIN, ROOMS_CLEAR, ROOMS_ALL, ROOMS_NEVER, ROOMS_NOTHING };
int rooms, roomsModels, roomsVertices;

#include "effects.h"

/* what waits in vertices[], or a model */
/* One rectangle of one colour, without depth: the RSX's own clearing is much faster than a pixel program. Also for a blend that only changes the
 * picture's alpha (nothing: see draw(); or black added to it). The pixels are those whose middle is inside, as the RSX draws them. */
static int sweep(int nothing)
{
    u64 test = reg(TEST), box = reg(SCISSOR), a = reg(ALPHA);
    u32 keep = reg(FRAME) >> 32;
    const u8 *color = recent[0].color;
    int wide = target->wide, dark = !color[0] && !color[1] && !color[2], alphaOnly = nothing || (dark && (BITS(a, 0, 8) & 0xCF) == 0x48), x0, x1, y0, y1;
    float sx = ACROSS(1024, wide) / 1024.0f, sy = DOWN(448, wide) / 448.0f;
    const float NEARLY = 0.5f + 1 / 512.0f; /* / 224 is not exact; places are at least 1/448 apart */

    if (BITS(regs[PRIM], 0, 3) != 6 || (BITS(regs[PRIM], 6, 1) && !alphaOnly) || BITS(test, 0, 1) || BITS(test, 14, 1) || (BITS(test, 16, 1) && BITS(test, 17, 2) != 1)
        || !BITS(reg(ZBUF), 32, 1) || keep || (color[3] && color[3] < 128)) { /* alphas in between: the RSX's rounding of a / 128 */
        return 0;
    }
    x0 = ceilf((recent[0].x + 1) * (WIDTH / 2) * sx - NEARLY), x1 = ceilf((recent[2].x + 1) * (WIDTH / 2) * sx - NEARLY);
    y0 = ceilf((1 - recent[0].y) * (HEIGHT / 2) * sy - NEARLY), y1 = ceilf((1 - recent[2].y) * (HEIGHT / 2) * sy - NEARLY);
    if (x0 >= x1 || y0 >= y1) { /* from another corner */
        return 0;
    }
#define INSIDE(low, high, from, to) low = low > (from) ? low : (from), high = high < (to) ? high : (to)
    INSIDE(x0, x1, ACROSS(BITS(box, 0, 11), wide), ACROSS(BITS(box, 16, 11) + 1, wide));
    INSIDE(y0, y1, DOWN(BITS(box, 32, 11), wide), DOWN(BITS(box, 48, 11) + 1, wide));
    INSIDE(x0, x1, 0, ACROSS(wide, wide));
    INSIDE(y0, y1, 0, DOWN(HEIGHT, wide));
    if (x0 < x1 && y0 < y1) {
        screenRoom();
        rsxSetScissor(rsx, x0, y0, x1 - x0, y1 - y0);
        rsxSetColorMask(rsx, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
        rsxSetClearColor(rsx, (color[3] ? 255u << 24 : 0) | color[0] << 16 | color[1] << 8 | color[2]);
        rsxClearSurface(rsx, GCM_CLEAR_A | (BITS(regs[PRIM], 6, 1) ? 0 : GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B));
    }
    return 1;
}

static int halves(void);

/* does the sprite show a texture of the picture's size with each pixel in its own place? */
static int inPlace(void)
{
    int i;
    for (i = 0; i < 4; i += 2) {
        if (fabsf((recent[i].x + 1) * (WIDTH / 2) - recent[i].u) > 1 / 64.0f || fabsf((1 - recent[i].y) * (HEIGHT / 2) - recent[i].v) > 1 / 64.0f) {
            return 0;
        }
    }
    return 1;
}

/* The dust: many sprites larger than the screen that add their colour * alpha, with alphas of 0 to 9 of 128. Rounded down, most of that is 0.
 * An SPU (spu/strips.c) finds where each adds something and writes the RSX's commands for it, while the PPU goes on. Until they are there, their first one
 * is a jump to itself. 0: no room or no SPU, so draw() does it as usual, with the same colours.
 * First alpha 0 for all of them, except those behind and inside another; then what is left of each. scissor: left, top, right, bottom.
 * Different from the PS2: where a sprite adds nothing over one before it that did, the picture's alpha stays 1 to 9 instead of 0. As far as seen the game only asks if it is 128 or more. */
static int sprinkle(int first, int count, int way, int edge[2][3], const int *scissor, u32 mask, gcmTexture *copy, int follows)
{
    static int last[4];
    Slot *slot = &slots[(stripsGate.posted + 1) % SLOTS];
    u32 at = slotsAt + (u32)((u8 *)slot - (u8 *)slots), covers = at + offsetof(Slot, cover), draws = at + offsetof(Slot, draws);

    if (effectsOn <= 0 || !slots || slot->list == screenSent + 1) {
        return 0;
    }
    slot->list = screenSent + 1; /* the RSX is done with all but this list's */
    slot->job = (Job){first, count, seenW, seenH, {{edge[0][0], edge[0][1], edge[0][2]}, {edge[1][0], edge[1][1], edge[1][2]}}, {scissor[0], scissor[1], scissor[2], scissor[3]},
                      .follows = follows && !memcmp(last, scissor, sizeof last)};
    memcpy(last, scissor, sizeof last);
    memcpy(slot->peaks, seenPeaks, sizeof slot->peaks);
    memcpy(slot->corners, kept, 4 * count * sizeof *kept);
    slot->cover[0] = JUMP | covers, slot->draws[0] = JUMP | draws;
    __atomic_store_n(&stripsGate.posted, stripsGate.posted + 1, __ATOMIC_SEQ_CST);

    screenRoom();
    rsxSetAlphaTestEnable(rsx, GCM_FALSE);
    rsxSetDepthWriteEnable(rsx, GCM_FALSE);
    if (mask & GCM_COLOR_MASK_A) {
        rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)programs[9], programAt[9], GCM_LOCATION_RSX);
        rsxSetColorMask(rsx, GCM_COLOR_MASK_A);
        rsxSetBlendFunc(rsx, GCM_ZERO, GCM_ONE, GCM_ZERO, GCM_ZERO);
        *rsx->current++ = covers | CALL;
        rsxSetBlendFunc(rsx, GCM_ONE, GCM_ONE, GCM_ONE, GCM_ZERO);
        mode(way);
        sprinkled = 1;
    }
    if (copy) {
        static const float numbers[3][4] = {{16, 1 / 256.0f, 1 / 1024.0f, 0.5f / 1024}, {255, 128, 0.5f, 1 / 128.0f}, {255 / 128.0f, 1 / 255.0f, 0, 0}};
        int i;
        rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)programs[14], programAt[14], GCM_LOCATION_RSX);
        modelProgram = -1;
        for (i = 0; i < 3; i++) {
            rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX2 + i, numbers[i]);
        }
        setTexture(0, copy);
    }
    rsxSetColorMask(rsx, mask);
    *rsx->current++ = draws | CALL;
    return 1;
}

/* For dust.fp: the first 64x64 texels of a texture 16 times as large, smoothed by gs.fp as the PS2 does it, in steps of 1/16. Made anew only when the texture
 * is another, one of 8 parts a list, as all at once took 25 ms. NULL until then, and where dust.fp cannot do what gs.fp does. The parts are no larger than
 * the depth, which is always set though not used. In lines: swizzled, the dust took 15% longer. */
static gcmTexture *enlarged(gcmTexture *t, int count, u64 clamp)
{
    enum { ALL = 1024, W = 512, H = 256, FROM = 32 };
    static const float numbers[5][4] = {{0, 0, 1, 1 / 256.0f}, {0, 0, 0, 0}, {255, 0.5f, 1 / 255.0f, 1 / 128.0f}, {0, 0, 1, 0}, {0, 128, 16, 1 / 16.0f}};
    static struct { u32 image, palette, sum, look, texa; } made;
    static gcmTexture copy;
    static Vertex *v;
    static u32 vAt, last;
    static int parts; /* 4 corners each */
    const Texture *of = (Texture *)((u8 *)t - offsetof(Texture, t));
    float size[4] = {1.0f / seenW, 1.0f / seenH, 1, 1 / 256.0f}, edges[4] = {0.5f / seenW, 0.5f / seenH, (seenW - 0.5f) / seenW, (seenH - 0.5f) / seenH};
    int i, j;

    if (!largeAt || (clamp & 15) != 5 || seenW < 64 || seenH < 64 || !BITS(reg(TEX1), 5, 1)) {
        return NULL;
    }
    for (i = 0; i < 4 * count; i++) { /* the RSX reads places up to 63 + 15/16 */
        const Vertex *k = &kept[i];
        if (k->q != 1 || k->u > 63.9f || k->v > 63.9f || k->color[0] != 128 || k->color[1] != 128 || k->color[2] != 128) {
            return NULL;
        }
    }
    if (made.image != of->image || made.palette != of->palette || made.sum != of->sum || made.look != of->look || made.texa != of->texa) {
        made.image = of->image, made.palette = of->palette, made.sum = of->sum, made.look = of->look, made.texa = of->texa;
        parts = 0;
    } else if (parts == FROM) {
        return &copy;
    } else if (last == screenSent) {
        return NULL;
    }
    last = screenSent;
    if (!v) {
        copy = plainTexture(ALL, ALL, largeAt);
        v = rsxMemalign(128, FROM * sizeof *v);
        rsxAddressToOffset(v, &vAt);
        for (i = 0; i < FROM; i++) {
            int x = (i & 3) == 1 || (i & 3) == 2, y = (i & 3) >= 2;
            union { Vertex v; u64 parts[4]; } new = {{2 * x - 1, 1 - 2 * y, 0, (i / 4 % 2 + x) * W / 16, (i / 8 + y) * H / 16, 1, {128, 128, 128, 128}}};
            for (j = 0; j < 4; j++) {
                ((volatile u64 *)&v[i])[j] = new.parts[j];
            }
        }
    }
    screenRoom();
    rsxSetWaitForIdle(rsx);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    mode(0);
    setTexture(0, t);
    for (i = 0; i < 5; i++) {
        rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX2 + i, i == 0 ? size : i == 1 ? edges : numbers[i]);
    }
    rsxSetDepthTestEnable(rsx, GCM_FALSE);
    rsxSetZCullEnable(rsx, GCM_FALSE, GCM_FALSE);
    rsxSetDepthWriteEnable(rsx, GCM_FALSE);
    rsxSetBlendEnable(rsx, GCM_FALSE);
    rsxSetAlphaTestEnable(rsx, GCM_FALSE);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, vAt, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0, 0, vAt + 12, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX1, 0, vAt + 24, sizeof(Vertex), 4, GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_RSX);
    screenPart(largeAt + parts / 8 * H * ALL * 4 + parts / 4 % 2 * W * 4, ALL * 4, W, H, W);
    rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, parts, 4);
    parts += 4;
    rsxSetWaitForIdle(rsx);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    screenRoom();
    screenTarget(target->at, target->wide, HEIGHT);
    modelProgram = -1;
    return parts == FROM ? &copy : NULL;
}

/* Ico's shadow (shadow.fp): the SPU looks where its three pictures have one, a fifth of the box around it, and has only that drawn. 0: see sprinkle() */
static int shadowParts(int first, const int *place, int repeats)
{
    Slot *slot = &slots[(stripsGate.posted + 1) % SLOTS];
    u32 draws = slotsAt + (u32)((u8 *)slot - (u8 *)slots) + offsetof(Slot, draws), number = stripsGate.posted + 1, at = 0;
    int i;

    if (effectsOn <= 0 || !slots || slot->list == screenSent + 1) {
        return 0;
    }
    slot->list = screenSent + 1;
    slot->job = (Job){.first = first, .scissor = {place[0], place[1], place[0] + place[2], place[1] + place[3]}, .pictures = shadowMain,
                      .label = (u32)(u64)gcmGetLabelAddress(LABEL_SHADOW), .number = number, .repeats = repeats};
    slot->draws[0] = JUMP | draws;
    __atomic_store_n(&stripsGate.posted, number, __ATOMIC_SEQ_CST);
    for (i = 0; i < 3; i++) { /* shadows[0] is the smallest */
        int side = 256 >> i;
        copyPixels(shadows[2 - i].t.offset, shadowAt + at, side, side, 0);
        at += side * side * 4;
    }
    screenRoom();
    rsxSetWaitForIdle(rsx);
    rsxSetWriteBackendLabel(rsx, LABEL_SHADOW, number);
    rsxFlushBuffer(rsx); /* let it begin */
    *rsx->current++ = draws | CALL;
    return 1;
}

/* Layers over the picture, larger than on the PS2, that the RSX smooths and blends by itself: motion blur (staticBlur.c), the picture shown last, and
 * softening (gsb_antiAlias), its copies of 256 and 128 pixels. 1: they are stored with alpha 128, 2: with the texture's. The glow (staticBlur.c), 3: added to the
 * picture, 4: the picture's alpha without its colours, for what glows. 5: the aura (staticBlur.c), blended by its own alpha */
static int pastes(int count)
{
    u64 tex0 = reg(TEX0);
    int place = BITS(tex0, 0, 14), size = BITS(tex0, 14, 20); /* width, kind, size */

    if (SMALLER && count == 4 && BITS(regs[PRIM], 0, 3) == 6 && BITS(regs[PRIM], 4, 1) && BITS(reg(TEX1), 5, 1) && !(reg(CLAMP) & 10)
        && !(reg(TEST) & 0x4000) && BITS(tex0, 34, 3) == 1) {
        if (BITS(regs[PRIM], 6, 1) && (reg(ALPHA) & 0xFF000000FF) == 0x8000000068 && BITS(reg(FRAME), 0, 9) == 0x40 && place == 0x3000 && !(regs[PABE] & 1)
            && size == (4 | 8 << 12 | 7 << 16) && *(u32 *)recent[0].color == 0x80808080) {
            return 3;
        }
        if (!BITS(regs[PRIM], 6, 1) && BITS(reg(FRAME), 0, 9) == 0x170 && place == 0x800 && size == (8 | 9 << 12 | 9 << 16) && *(u32 *)recent[0].color == 128) {
            return 4;
        }
        if (BITS(regs[PRIM], 6, 1) && BITS(reg(ALPHA), 0, 8) == 0x44 && BITS(reg(FRAME), 0, 9) == 0x40 && place == 0x3F00 && !(regs[PABE] & 1) && !(reg(TEST) & 1)
            && size == (2 | 7 << 12 | 7 << 16) && recent[0].color[3] == 128) {
            return 5;
        }
    }

    if (!SMALLER || count != 4 || BITS(regs[PRIM], 0, 3) != 6 || !BITS(regs[PRIM], 4, 1) || !BITS(regs[PRIM], 6, 1) || BITS(reg(ALPHA), 0, 8) != 0x64
        || !BITS(reg(ALPHA), 32, 8) || BITS(reg(ALPHA), 32, 8) > 128 || (reg(TEST) & 0x4001) || !BITS(reg(TEX1), 5, 1) || (reg(CLAMP) & 10)
        || *(u32 *)recent[0].color != 0x80808080 || (regs[PABE] & 1) || BITS(reg(FRAME), 0, 9) != 0x40) {
        return 0;
    }
    return place == 0 && BITS(tex0, 20, 6) == 1 && BITS(regs[TEXA], 0, 8) == 128 && !BITS(regs[TEXA], 15, 1) ? 1
        : ((place == 0x2800 && size == (4 | 8 << 12 | 8 << 16)) || (place == 0x2C00 && size == (2 | 7 << 12 | 7 << 16))) && BITS(tex0, 34, 3) == 1 ? 2 : 0;
}

/* How much the PS2 loses on average by rounding a model's blend down: nothing with alpha 128. With 127 a colour that is only added loses a whole step, as
 * 127/128 of it is just under the next number; that shows where dozens of faint beams of light lie over each other. One that is taken from the picture (0x42, 0x62) takes more. alpha: the one it blends by */
static int taken(void) { return BITS(regs[PRIM], 6, 1) && (reg(ALPHA) & 0xCF) == 0x42; }

static float blendLoss(int blended, float alpha)
{
    return !blended || alpha >= 128 ? 0 : taken() ? 1 / 256.0f - 0.5f : alpha > 126.5f && (reg(ALPHA) & 0xCF) == 0x48 ? 1 : 0.5f;
}

static void draw(const Model *model)
{
    static const u32 alphaTests[8] = {GCM_NEVER, GCM_ALWAYS, GCM_LESS, GCM_LEQUAL, GCM_EQUAL, GCM_GEQUAL, GCM_GREATER, GCM_NOTEQUAL};
    static const u32 others[8] = {GCM_ALWAYS, GCM_NEVER, GCM_GEQUAL, GCM_GREATER, GCM_NOTEQUAL, GCM_LESS, GCM_LEQUAL, GCM_EQUAL};
    static gcmTexture *plain;
    u64 test = reg(TEST), frame = reg(FRAME), box = reg(SCISSOR), clamp = reg(CLAMP), tex0 = reg(TEX0);
    int first = drawn, textured = BITS(regs[PRIM], 4, 1), onAlpha = BITS(test, 0, 1), z = BITS(test, 16, 1) ? BITS(test, 17, 2) : 1, i;
    int depthOn = !BITS(reg(ZBUF), 32, 1), mask = 0, fail = BITS(test, 12, 2), ref = (BITS(test, 4, 8) * 255 + 64) / 128;
    ref = ref > 255 ? 171 : ref; /* only the glow's (staticBlur.c): open sky, alpha 192, which is kept as 255, or it and its neighbours smoothed, against 129 */
    float c[5][4] = {{1, 1, 0, 1 / 256.0f}, {0, 0, 1, 1}, {255, 0.5f, 1 / 255.0f, 1 / 128.0f}, {0, 0, 1, 0}, {0, 128, 16, 1 / 16.0f}};
    int body = model && model->perVertex >= 5, bonesTo = 27, over = runsOver(), counts = counted();
    /* alpha 0 over the picture (ALPHA 0x44): only the picture's alpha changes, which the RSX does alone */
    int nothing = !model && !textured && !alphas && BITS(reg(ALPHA), 0, 8) == 0x44 && !BITS(test, 14, 1);
    int paste = !model && !over ? pastes(used - first) : 0, half = !model && !over && fine && halves(), exact = !nothing && !paste && exactly(!!model);
    int way = counts ? 7 : paste ? PASTE : half ? HALVE : model ? 1 + body : !textured ? 4 + exact : !exact ? 0 : BITS(reg(TEX1), 5, 1) ? 3 : 6;
    /* Shadow.c lays its picture over the game's: pixels with alpha 0 stay as they are */
    int shadow = exact && textured && BITS(test, 0, 16) == 0x400D && BITS(reg(ALPHA), 0, 8) == 0x44, together = 0, even = 0, place[4];
    gcmTexture *t = plain, *copy;
    Target *into;
    int dust, follows = sprinkled;

    /* one colour with one alpha, all over: what color.fp can do */
    int evenly = exact && !textured && BITS(reg(ALPHA), 0, 8) == 0x44 && !BITS(test, 14, 1) && used - first == 4 && recent[0].color[3] <= 128;
    /* the fog, each pixel's from its own depth: what fogged.fp can do */
    int fogs = way == 6 && BITS(tex0, 20, 6) == 0x1B && depthCopy && BITS(tex0, 0, 14) == depthCopy && BITS(tex0, 34, 3) == 1 && BITS(reg(ALPHA), 0, 8) == 0x44
        && !BITS(test, 14, 1) && !onAlpha && used - first == 4 && *(u32 *)recent[0].color == 0x80808080 && BITS(frame, 16, 6) * 64 == WIDTH && inPlace();
    gcmTexture *colors = NULL;
    int blended = model && BITS(regs[PRIM], 6, 1), wide = area > WIDTH * HEIGHT / 8, whole = area >= WIDTH * HEIGHT, front = sidesDrawn, lastBack = backsDrawn;
    fine = fine && !model && BITS(regs[PRIM], 0, 3) == 6;
    if (!model && hazes() && !nothing && whole && BITS(frame, 0, 9) == 0x40) {
        owed += 0.5f;
    }
    drawn = used, sidesDrawn = sidesUsed, backsDrawn = backs;
    area = alphas = 0;
    if (first == used && front == sidesUsed && lastBack == backs && !model) {
        return;
    }
    sprinkled = 0;
    if (BITS(frame, 0, 9) == 0x142 && !over) { /* Shadow.c clears it, then adds only volumes, see add() */
        int black = !model && !textured && !*(u32 *)vertices[first].color;
        shade[0] = shade[1] = black ? 1e9f : 0;
        shade[2] = shade[3] = black ? -1e9f : 1e9f;
    }
    if (shadow) { /* only as far as the smallest size can spread: under 32 pixels */
        for (i = 0; i < 2; i++) {
            float low = shade[i] - 32, high = shade[2 + i] + 32, most = i ? HEIGHT : WIDTH;
            place[i] = low > 0 ? low : 0;
            place[2 + i] = (high < most ? high : most) - place[i];
        }
        if (shade[0] > shade[2] || place[2] <= 0 || place[3] <= 0) {
            return;
        }
        place[0] = ACROSS(place[0], WIDTH), place[2] = ACROSS(place[2], WIDTH);
        place[1] = DOWN(place[1], WIDTH), place[3] = DOWN(place[3], WIDTH);
    }
    if (BITS(frame, 24, 6) > 1) {
        NOT_YET("drawing in another format");
        return;
    }
    if (!model && effectsTake(first, textured, exact, shadow)) {
        return;
    }
    effectsFlush();
    way = evenly ? 8 : fogs ? 11 : way;
    mark((way == 8 ? 5 : fogs ? 6 : paste ? 7 : half ? 0 : way) | (BITS(frame, 16, 6) * 64 != WIDTH) << 3 | over << 4 | (!model && wide) << 5 | shadow << 6 | blended << 7, model ? 0 : used - first);
    if (textured) {
        if (!(t = fogs ? fog(tex0, &colors) : texture(tex0))) {
            return;
        }
        for (i = 0; i < 2; i++) { /* across, down */
            int mode = BITS(clamp, 2 * i, 2), size = i ? seenH : seenW;
            float times = fine ? (float)(i ? t->height : t->width) / size : 1;
            size *= times;
            c[0][i] = 1.0f / size;
            c[3][i] = mode == 0;
            c[1][i] = ((mode == 2 ? BITS(clamp, 4 + 20 * i, 10) * times : 0) + 0.5f) / size;
            c[1][2 + i] = ((mode == 2 ? (BITS(clamp, 14 + 20 * i, 10) + 1) * times - 1 : size - 1) + 0.5f) / size;
            if (mode == 3) {
                NOT_YET("repeating a part of a texture");
            }
        }
        c[0][2] = BITS(reg(TEX1), 5, 1);
        if (!BITS(tex0, 34, 1)) {
            c[3][2] = 0, c[3][3] = 128;
        } else if (t->remap == GREY) {
            c[3][2] = 0, c[3][3] = seenAlpha[0];
        } else if (BITS(tex0, 20, 6) == 1 && !BITS(regs[TEXA], 15, 1)) {
            c[3][2] = 0, c[3][3] = BITS(regs[TEXA], 0, 8);
        } else if (t->format & GCM_TEXTURE_FORMAT_LIN && BITS(tex0, 20, 6) < 2) { /* drawn: 255 for 128 */
            c[3][2] = 128 / 255.0f, c[3][3] = 1 / 256.0f;
        }
        if (shadow) {
            static const u16 from[3] = {0x3D40, 0x3C40, 0x3840}; /* 64, 128 and 256 wide */
            i = shadowCount;
            if (BITS(tex0, 0, 14) == from[i] && seenW == 64 << i && seenH == 64 << i && !BITS(tex0, 20, 6) && BITS(tex0, 34, 3) == 1 && BITS(reg(TEX1), 5, 1)
                && !(clamp & 10) && recent[0].color[3] <= 128 && used - first == 4) {
                shadows[i].t = *t;
                memcpy(shadows[i].color, recent[0].color, 4);
                if (++shadowCount < 3) {
                    return;
                }
                together = 1, way = 9;
            } else if (i) {
                NOT_YET("Ico's shadow in another order");
            }
            shadowCount = 0;
        }
        if (BITS(tex0, 35, 2) > 1 && !exact && regs[RGBAQ] >> 24 & 255) { /* with alpha 0 as the other one, see kick() */
            NOT_YET("highlights (TFX)");
        }
    } else if (!plain) { /* 128 in all colours: changes nothing */
        static Texture one;
        int n = 64;
        u32 at;
        one.pixels = rsxMemalign(128, n);
        memset(one.pixels, 128, n);
        rsxAddressToOffset(one.pixels, &at);
        one.t = plainTexture(1, 1, at);
        one.t.pitch = n;
        t = plain = &one.t;
    }
    if (!(into = drawInto(frame))) {
        return;
    }
    aim(into);
    into->under = over && into->page != 0x142;
    glowed = into->page == 0x180 ? screenSent : glowed;
    copies[into - targets].rows = 0; /* main memory has it as it was before */
    /* sprites that only add to the picture, whatever the depth */
    dust = way == 0 && !model && textured && !over && !depthOn && (!onAlpha || fail == 1) && BITS(regs[PRIM], 0, 3) == 6 && BITS(regs[PRIM], 6, 1)
        && BITS(reg(ALPHA), 0, 8) == 0x48 && BITS(tex0, 34, 3) == 1 && seenPeaks && t->remap != GREY && !BITS(test, 14, 1) && target->wide == WIDTH
        && used - first <= 4 * SPRITES;
    copy = dust ? enlarged(t, (used - first) / 4, clamp) : NULL;
    if (into->page == 0x142 && !over) {
        counting = COUNT && sides && whole && into->wide == WIDTH && !model && !textured && !BITS(regs[PRIM], 6, 1) && !*(u32 *)vertices[first].color;
        if (counting && SMALLER) {
            gcmTexture depth = plainTexture(PICTURE_W, PICTURE_H, depthAt), small = plainTexture(WIDTH, HEIGHT, depthAt + DEPTH_H * depthPitch);
            depth.pitch = small.pitch = depthPitch;
            redraw(16, &depth, NULL, &small); /* the stencil is 0 then */
        }
        if (counting) { /* the large one too when it is not used: without this, the blended models after it take twice as long on the console */
            screenRoom();
            rsxSetScissor(rsx, 0, 0, PICTURE_W, PICTURE_H);
            rsxSetStencilMask(rsx, 255);
            rsxClearSurface(rsx, GCM_CLEAR_S);
        }
    }
    if (BITS(test, 14, 1) && !exact) { /* what these draws write themselves to the alpha is left out until something else is drawn */
        if (!marked) {
            static gcmTexture unused;
            gcmTexture now = plainTexture(ACROSS(target->wide, target->wide), DOWN(target->height, target->wide), target->at);
            if (!unused.offset) {
                unused = large(HEIGHT);
            }
            redraw(5, &now, NULL, &unused);
            marked = 1;
        }
        screenRoom();
        rsxSetStencilTestEnable(rsx, GCM_TRUE);
        rsxSetStencilFunc(rsx, GCM_EQUAL, BITS(test, 15, 1), 1);
        rsxSetStencilOp(rsx, GCM_KEEP, GCM_KEEP, GCM_KEEP);
    } else {
        marked = 0;
    }
    if (!model && !textured && !over && used - first == 4 && sweep(nothing)) {
        return;
    }
    screenRoom();
    if (way == 1 && textured && !model->colors && !numbers[23][0] && !numbers[23][1] && numbers[23][2] == 1
        && (c[3][2] == 0 || seenAlpha[0] == seenAlpha[1])) {
        way = SMALLER ? QUICKLAYER : LAYER;
    } else if (SMALLER && way == 1 && textured && (!blended || BITS(reg(ALPHA), 0, 8) == 0x44 || BITS(reg(ALPHA), 0, 8) == 0x48)) {
        way = QUICK;
    } else if (SMALLER && way == 2 && textured && !blended) {
        way = QUICKBODY;
    }
    int evened = way >= QUICK && way <= QUICKBODY && textured && !blended && lastTexture && t == &lastTexture->t && lastTexture->evens ? QUICKEVEN - QUICK : 0;
    /* Mist that is only added: many of its pixels add 0, and to read and write the picture for them is most of what it costs. The alpha test leaves them
     * out: the same colours. Their alpha is not written then, which only the glow would read after the mist. */
    int faint = way == QUICKLAYER && blended && (reg(ALPHA) & 0xCF) == 0x48 && !depthOn && (!onAlpha || fail == 1) && !(regs[FBA] & 1) && !BITS(test, 14, 1)
        && seenAlpha[0] && model->alpha[0] > 1 && into->page == 0x40 && screenSent - glowed > 8 ? QUICKFAINT - QUICKLAYER : 0;
    if (modelProgram != way + evened + faint) {
        mode(way + evened + faint);
    }
    for (; body && boneCount; bones += 4 * i, boneCount -= i) { /* a part at a time, as much as screenRoom() makes room for */
        i = boneCount < 64 ? boneCount : 64;
        rsxLoadVertexProgramParameterBlock(rsx, bonesTo, i, bones);
        bonesTo += i;
        screenRoom();
    }
    if (model) {
        int size = body ? sizeof(BodyVertex) : sizeof(ModelVertex);
        u64 offset = reg(XYOFFSET);
        numbers[20][0] = 0.5f - WIDTH / 2 - BITS(offset, 0, 16) / 16.0f;
        numbers[20][1] = 0.5f - HEIGHT / 2 - BITS(offset, 32, 16) / 16.0f;
        numbers[21][3] = evened ? 255 / 16384.0f : way == QUICK || way == QUICKBODY ? 1 / 128.0f : 1 / 255.0f; /* even()'s 128 is read as 128/255 */
        numbers[22][2] = textured && way < QUICK ? seenW : 1;
        numbers[22][3] = textured && way < QUICK ? seenH : 1;
        if (body) {
            int alone = textured && BITS(tex0, 35, 2) == 1; /* DECAL: the texture's own colours */
            numbers[24][1] = alone ? 128 : 0;
            numbers[24][3] = !alone;
        }
        if (textured && BITS(tex0, 35, 2) > body) {
            NOT_YET("a model with another texture function (TFX)");
        }
        rsxLoadVertexProgramParameterBlock(rsx, numbersNew ? 0 : 20, numbersNew ? 27 : 5, numbers[numbersNew ? 0 : 20]);
        numbersNew = 0;
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, model->vertices, size, 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0, 0, model->vertices + 12, size, 2, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX1, 0, model->vertices + 20, size, 4, GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_RSX);
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_NORMAL, 0, model->vertices + 24, size, 4, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
        if (body) {
            rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX7, 0, model->vertices + sizeof(ModelVertex), size, 4, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
        }
    }
    if (model) {
        c[3][0] = 1 / 128.0f, c[3][1] = 1 / 256.0f, c[4][2] = 255, c[0][3] = 0; /* see mesh.fp */
        c[0][2] = (float)((int)(reg(TEX1) >> 32 << 20) >> 20) / 16; /* K */
        if (SMALLER && !blended) { /* finer textures, as there are more pixels. Not for see-through ones: finer leaves and mist cover less and look darker */
            c[0][2] -= FINER;
        }
        if (evened) { /* where in even()'s colours: from -FINER to 3 */
            c[0][0] = (EVENS - 1) / (3 + FINER) / EVENS, c[0][1] = FINER * c[0][0] + 0.5f / EVENS;
        }
    }
    blend(c[4], exact);
    if (regs[FBA] & 1) {
        /* These surfaces keep an alpha of 128 or more, which tells Shadow.c to leave them without shadows: here, from the least alpha that passes the test on */
        int kind = onAlpha ? BITS(test, 1, 3) : 1, least = BITS(test, 4, 8) + (kind == 6);
        if (!model || (kind != 1 && kind != 5 && kind != 6)) {
            NOT_YET("a forced alpha (FBA) for a sprite or another alpha test");
        } else if (!blended) { /* blend() has the others */
            c[2][3] = 1.0f / (kind == 1 || !least ? 1 : least);
            ref = 255 - (kind == 6);
        }
    }
    if (textured && into->page == 0x180 && BITS(tex0, 0, 14) == 0x2A00 && BITS(reg(ALPHA), 0, 8) == 0x48) {
        /* The glow's haze, as strong as the alpha at the sun. Open sky's is 192, kept as 128 here; its 20 passes take the same off both by rounding down. */
        c[4][0] *= 1.5f, c[4][1] = 24;
    }
    if (model) {
        c[4][0] /= 128, c[4][1] /= 128;
    }
    if (way == LAYER || way == QUICKLAYER) { /* what mesh.fp works out for each pixel */
        float a = floorf((seenAlpha[0] * c[3][2] + c[3][3]) * model->color[3] / 128 + 1 / 256.0f);
        a = a > 255 ? 255 : a;
        for (i = 0; i < 3; i++) {
            c[1][i] = model->color[i] / 128.0f;
        }
        c[1][3] = 1 / 256.0f;
        c[4][0] = a * c[4][0] + c[4][1], c[4][1] = taken() ? 255 / 256.0f : 1 / 256.0f, c[4][3] = a * c[2][3]; /* 1/128, or FBA's */
        if (way == QUICKLAYER) { /* taken off: what the PS2 loses on average, half a step for the colour and the blend's */
            for (i = 0; i < 3; i++) {
                c[1][i] *= evened ? c[4][0] * 255 / 128 : c[4][0];
            }
            float loss = blendLoss(blended, c[4][0] * 128);
            c[1][3] = -(0.5f * c[4][0] + loss) / 255;
            c[4][0] -= loss / 255; /* the most: 255 before the blend */
            c[0][0] = 0.5f / 255; /* for quickfaint.fp: less adds 0 */
        }
    } else if (way == QUICK || way == QUICKBODY) {
        float a = (seenAlpha[0] + seenAlpha[1]) * 0.5f * c[3][2] + c[3][3];
        a *= (model->alpha[0] + model->alpha[1]) / 256.0f; /* 128 is 1 */
        c[3][2] *= 255 * c[2][3], c[3][3] *= c[2][3];
        if (evened) { /* the vertices' alpha is 255/128 times too much, as their colour */
            c[3][2] *= 128 / 255.0f, c[3][3] *= 128 / 255.0f;
        }
        c[2][0] = c[2][1] = c[2][2] = -(0.5f + blendLoss(blended, a) * 128 / (a > 16 ? a : 16)) / 255, c[2][3] = 0;
        if (blended) {
            rsxSetBlendFunc(rsx, GCM_SRC_ALPHA, BITS(reg(ALPHA), 0, 8) == 0x44 ? GCM_ONE_MINUS_SRC_ALPHA : GCM_ONE, GCM_ONE, regs[FBA] & 1 ? GCM_ONE : GCM_ZERO);
        }
    }
    if (paste || half) {
        t->format |= GCM_TEXTURE_FORMAT_UNRM; /* see paste.fp; a drawn picture's is made anew each time */
    }
    if (half) {
        float across = 0.433f * ACROSS(1024, WIDTH) / 1024, down = 0.433f * PICTURE_H / HEIGHT;
        c[1][0] = 0.25f, c[3][0] = across, c[3][1] = down, c[3][2] = -across, c[3][3] = -down;
    } else if (paste == 5) {
        for (i = 0; i < 3; i++) {
            c[4][i] = recent[0].color[i] / 128.0f;
        }
        c[4][3] = 1, c[3][0] = 1 / 255.0f; /* taken off: half a step for the colour, half for smoothing */
        rsxSetBlendFunc(rsx, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_ONE, GCM_ZERO);
    } else if (paste > 2) {
        c[4][0] = c[4][1] = c[4][2] = paste == 3, c[4][3] = 1;
        c[3][0] = paste == 3 ? 0.5f / 255 : 0; /* what the PS2 loses in smoothing */
    } else if (paste) {
        c[4][0] = c[4][1] = c[4][2] = c[4][3] = 1;
        t->remap = paste == 1 ? 0xa9e4 : t->remap; /* alpha 255 */
        i = 63 / BITS(reg(ALPHA), 32, 8); /* whole steps, as the RSX rounds the colour before it blends: under a half after it, so where both are the same, nothing changes */
        c[3][0] = i / 255.0f;
        /* what the PS2 loses more, on average: half a step in the blend, and in smoothing the texture and making it */
        owed += 0.5f + ((paste == 1 ? 0.4f : BITS(tex0, 0, 14) == 0x2800 ? 1.5f : 2.25f) - i) * BITS(reg(ALPHA), 32, 8) / 128;
        rsxSetBlendFunc(rsx, GCM_CONSTANT_ALPHA, GCM_ONE_MINUS_CONSTANT_ALPHA, GCM_ONE, GCM_ZERO); /* paste.fp does not multiply */
    } else if (way == 8) {
        const u8 *color = recent[0].color;
        float a = color[3] / 128.0f, new[4][4] = {{0.5f, -0.5f, 1 / 256.0f, 0}, {color[0] * a + 1 / 256.0f, color[1] * a + 1 / 256.0f, color[2] * a + 1 / 256.0f, 1 - a},
                                                  {255, 0.5f, 1 / 255.0f, 1 / 128.0f}, {a, 0, 0, 0}};
        memcpy(c, new, sizeof new);
    } else if (fogs) {
        static const float new[4][4] = {{0.5f, -0.5f, 1 / 256.0f, 1 + 1 / 262144.0f}, {255, 0.5f, -110, 1 / 65536.0f}, {1 / 256.0f, 0.5f / 256, 0.5f, 0},
                                        {1 / 128.0f, 1 / 256.0f, 1 / 255.0f, 0}};
        memcpy(c, new, sizeof new);
        setTexture(2, colors);
    } else if (together) {
        const u8 *color = shadows[2].color;
        float new[5][4] = {{0.5f, -0.5f, 1 / 256.0f, 128 / 255.0f}, {color[0] / 128.0f, color[1] / 128.0f, color[2] / 128.0f, 16}, {255, 0.5f, 1 / 255.0f, 1 / 128.0f},
                           {shadows[0].color[3] / 128.0f, shadows[1].color[3] / 128.0f, color[3] / 128.0f, 1 / 16.0f}, {4, -3 + 1 / 256.0f, 8, -2 + 1 / 256.0f}};
        float place[4] = {1 / 64.0f, !(clamp & 1), 0, 0};
        memcpy(c, new, sizeof new);
        rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX7, place);
        setTexture(2, &shadows[0].t);
        setTexture(3, &shadows[1].t);
    }
    for (i = 0; i < 5; i++) {
        rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX2 + i, c[i]);
    }
    setTexture(0, t);
    if (evened) {
        gcmTexture evens = plainTexture(EVENS, 1, lastTexture->evens);
        setTexture(1, &evens);
        if (BITS(reg(TEX1), 6, 1)) {
            rsxTextureFilter(rsx, 1, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
        }
    }
    if (paste || half) {
        rsxTextureFilter(rsx, 0, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
    }
    if (model && textured) {
        static const u8 filters[6] = {GCM_TEXTURE_NEAREST, GCM_TEXTURE_LINEAR, GCM_TEXTURE_NEAREST_MIPMAP_NEAREST, GCM_TEXTURE_NEAREST_MIPMAP_LINEAR,
                                      GCM_TEXTURE_LINEAR_MIPMAP_NEAREST, GCM_TEXTURE_LINEAR_MIPMAP_LINEAR};
        u64 tex1 = reg(TEX1);
        if (BITS(tex1, 0, 1) || BITS(tex1, 19, 2) || (clamp & 10)) {
            NOT_YET("a model with its texture's size or edge chosen in another way");
        }
        rsxTextureControl(rsx, 0, GCM_TRUE, 0, (t->mipmap - 1) << 8, GCM_TEXTURE_MAX_ANISO_1);
        rsxTextureFilter(rsx, 0, 0, filters[BITS(tex1, 6, 3) % 6], BITS(tex1, 5, 1) ? GCM_TEXTURE_LINEAR : GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
        rsxTextureOptimization(rsx, 0, 0, 0, 0); /* mix two sizes as the PS2 does: by default the RSX takes a shortcut, which looks coarser. RPCS3 has none */
        rsxTextureWrapMode(rsx, 0, clamp & 1 ? GCM_TEXTURE_CLAMP_TO_EDGE : GCM_TEXTURE_REPEAT, clamp & 4 ? GCM_TEXTURE_CLAMP_TO_EDGE : GCM_TEXTURE_REPEAT,
                           GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
    }
    if (shadow) {
        rsxSetScissor(rsx, place[0], place[1], place[2], place[3]);
    } else {
        int left = ACROSS(BITS(box, 0, 11), target->wide), top = DOWN(BITS(box, 32, 11), target->wide);
        rsxSetScissor(rsx, left, top, ACROSS(BITS(box, 16, 11) + 1, target->wide) - left, DOWN(BITS(box, 48, 11) + 1, target->wide) - top);
    }
    if (blended && rooms == ROOMS_NOTHING) {
        rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)programs[9], programAt[9], GCM_LOCATION_RSX);
        modelProgram = -1;
    } else if (blended && rooms >= ROOMS_CLEAR) {
        onAlpha = rooms == ROOMS_NEVER && onAlpha, depthOn = 0, z = rooms == ROOMS_ALL ? 1 : rooms == ROOMS_NEVER ? 0 : z;
    }
    rsxSetDepthTestEnable(rsx, GCM_TRUE); /* off would also stop writing */
    rsxSetDepthFunc(rsx, z == 0 ? GCM_NEVER : z == 1 ? GCM_ALWAYS : z == 2 ? GCM_GEQUAL : GCM_GREATER);
    if (depthCulls && z == 1 && depthOn && into->wide == WIDTH) { /* depths that may be farther: what Zcull knows is wrong until the next clear */
        rsxSetZCullInvalidate(rsx);
        depthCulls = 0;
    }
    rsxSetZCullEnable(rsx, depthCulls && z > 1 && into->wide == WIDTH, GCM_FALSE); /* it knows only the picture's depth */
    for (i = 0; i < 4; i++) { /* bits that must not change: only whole colours */
        u32 keep = BITS(frame, 32 + 8 * i, 8);
        if (keep != 255) {
            mask |= i == 0 ? GCM_COLOR_MASK_R : i == 1 ? GCM_COLOR_MASK_G : i == 2 ? GCM_COLOR_MASK_B : GCM_COLOR_MASK_A;
        }
        if (keep && keep != 255) {
            NOT_YET("a mask for some bits of a colour");
        }
    }
    if (counts) {
        /* A larger picture's shadows are counted at the PS2's size: Shadow.c only reads them at half of it and less. In the same depth memory, below
         * the picture's. */
        if (SMALLER) {
            float scale[4] = {WIDTH / 2, HEIGHT / -2.0f, 1, 0}, middle[4] = {WIDTH / 2, DEPTH_H + HEIGHT / 2, 0, 0};
            screenRoom();
            screenPart(into->at, PICTURE_W * 4, WIDTH, DEPTH_H + HEIGHT, WIDTH); /* its colours are not written */
            rsxSetViewport(rsx, 0, DEPTH_H, WIDTH, HEIGHT, 0.0f, 1.0f, scale, middle);
            rsxSetScissor(rsx, BITS(box, 0, 11), DEPTH_H + BITS(box, 32, 11), BITS(box, 16, 11) + 1 - BITS(box, 0, 11), BITS(box, 48, 11) + 1 - BITS(box, 32, 11));
            rsxSetZCullEnable(rsx, GCM_FALSE, GCM_FALSE);
        }
        counting = 2;
        rsxSetAlphaTestEnable(rsx, GCM_FALSE);
        rsxSetBlendEnable(rsx, GCM_FALSE);
        rsxSetDepthWriteEnable(rsx, GCM_FALSE);
        rsxSetColorMask(rsx, 0);
        rsxSetStencilTestEnable(rsx, GCM_TRUE);
        rsxSetStencilMask(rsx, 255);
        rsxSetStencilFunc(rsx, GCM_ALWAYS, 0, 255);
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, sidesAt, sizeof(Side), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_CELL);
        if (front < sidesUsed) {
            rsxSetStencilOp(rsx, GCM_KEEP, GCM_KEEP, GCM_INCR_WRAP);
            rsxDrawVertexArray(rsx, GCM_TYPE_TRIANGLES, front, sidesUsed - front);
        }
        if (backs < lastBack) {
            rsxSetStencilOp(rsx, GCM_KEEP, GCM_KEEP, GCM_DECR_WRAP);
            rsxDrawVertexArray(rsx, GCM_TYPE_TRIANGLES, backs, lastBack - backs);
        }
        modelProgram = -1; /* the next one sets its own vertices */
        rsxSetStencilTestEnable(rsx, GCM_FALSE);
        if (SMALLER) {
            rsxSetWaitForIdle(rsx);
            screenTarget(into->at, into->wide, HEIGHT);
        }
        return;
    }
    if (!over && onAlpha && fail) {
        even = evenAlpha(model, textured, depthOn);
    }
    if (dust) {
        int left = ACROSS(BITS(box, 0, 11), WIDTH), top = DOWN(BITS(box, 32, 11), WIDTH);
        int scissor[4] = {left, top, ACROSS(BITS(box, 16, 11) + 1, WIDTH), DOWN(BITS(box, 48, 11) + 1, WIDTH)}, edge[2][3];
        float all = 0; /* 4 is a whole screen; draw()'s own area is 0 for these sprites, see the end of the routine that makes them */
        for (i = 0; i < used - first; i += 4) {
            all += fabsf((kept[i + 2].x - kept[i].x) * (kept[i + 2].y - kept[i].y));
        }
        for (i = 0; i < 2; i++) {
            int kind = BITS(clamp, 2 * i, 2), size = i ? seenH : seenW;
            edge[i][0] = kind == 0;
            edge[i][1] = kind == 2 ? BITS(clamp, 4 + 20 * i, 10) : 0;
            edge[i][2] = kind == 2 && (int)BITS(clamp, 14 + 20 * i, 10) < size ? (int)BITS(clamp, 14 + 20 * i, 10) : size - 1;
        }
        if (all > 1 && sprinkle(first, (used - first) / 4, way, edge, scissor, mask, copy, follows)) { /* else not worth it */
            return;
        }
    }
    for (i = even < 0; i < (over || (onAlpha && fail && even < 1) ? 2 : 1); i++) { /* second time: pixels that fail the alpha test, which still write colour or depth */
        rsxSetAlphaTestEnable(rsx, onAlpha && !even);
        rsxSetAlphaFunc(rsx, (i ? others : alphaTests)[BITS(test, 1, 3)], ref);
        rsxSetDepthWriteEnable(rsx, depthOn && (!i || fail == 2));
        rsxSetColorMask(rsx, !i || fail == 1 ? mask : fail == 2 ? 0 : mask & ~GCM_COLOR_MASK_A);
        if (faint) {
            rsxSetAlphaTestEnable(rsx, GCM_TRUE);
            rsxSetAlphaFunc(rsx, GCM_GREATER, 0);
        }
        if (over) {
            rsxSetAlphaTestEnable(rsx, GCM_TRUE);
            rsxSetAlphaFunc(rsx, i ? GCM_EQUAL : GCM_GREATER, 0);
            rsxSetBlendEquation(rsx, i ? GCM_FUNC_REVERSE_SUBTRACT : GCM_FUNC_ADD, GCM_FUNC_ADD);
            rsxSetColorMask(rsx, i ? mask & ~GCM_COLOR_MASK_A : mask);
        }
        if (model) {
            roomsModels++, roomsVertices += model->count;
            rsxDrawIndexArray(rsx, GCM_TYPE_TRIANGLES, model->indices, model->count, GCM_INDEX_TYPE_16B, GCM_LOCATION_RSX);
        } else if (!together || !shadowParts(first, place, !(clamp & 1))) {
            rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, first, used - first);
        }
    }
    if (marked) {
        rsxSetStencilTestEnable(rsx, GCM_FALSE);
    }
}

static void add(float x, float y, const Vertex *v, const Vertex *flat)
{
    union { Vertex v; u64 parts[4]; } new = {*v};
    int i, over = runsOver();
    volatile u64 *to = (u64 *)&vertices[used++];
    u64 offset = reg(XYOFFSET);

    memcpy(new.v.color, flat->color, 4);
    alphas |= new.v.color[3];
    if (over) {
        float at[2] = {x - BITS(offset, 0, 16) / 16.0f, y - BITS(offset, 32, 16) / 16.0f};
        for (i = 0; i < 2; i++) {
            shade[i] = at[i] < shade[i] ? at[i] : shade[i];
            shade[2 + i] = at[i] > shade[2 + i] ? at[i] : shade[2 + i];
        }
        int high = new.v.color[0] > 127;
        for (i = 0; high && i < 3; i++) {
            new.v.color[i] = -new.v.color[i];
        }
        if (high == (BITS(reg(FRAME), 0, 9) == 0x142)) {
            new.v.color[3] = 0;
        }
    }
    /* half a pixel more: the PS2's pixels have their middle on whole numbers */
    new.v.x = (x - BITS(offset, 0, 16) / 16.0f + 0.5f) / (WIDTH / 2) - 1;
    new.v.y = 1 - (y - BITS(offset, 32, 16) / 16.0f + 0.5f) / (HEIGHT / 2);
    recent[(used - 1) & 3] = new.v;
    if (used - drawn <= 4 * SPRITES) {
        kept[used - drawn - 1] = new.v;
    }
    for (i = 0; i < 4; i++) { /* the console stops at a write of 8 bytes to the RSX's memory that is not on a multiple of 8 */
        to[i] = new.parts[i];
    }
}

/* a place on the GS's screen, as add() does it; z: already as the RSX has it */
static inline Side sideAt(float x, float y, float z, float left, float top, float *within)
{
    x -= left, y -= top;
    within[0] = x < within[0] ? x : within[0], within[1] = y < within[1] ? y : within[1];
    within[2] = x > within[2] ? x : within[2], within[3] = y > within[3] ? y : within[3];
    return (Side){(x + 0.5f) / (WIDTH / 2) - 1, 1 - (y + 0.5f) / (HEIGHT / 2), z};
}

static inline void side(const Side *a, const Side *b, const Side *c, int count)
{
    Side *to;
    if (count != 4 && count != 252) {
        NOT_YET("a shadow count other than 1");
    }
    if (sidesUsed + 3 > backs) {
        return;
    }
    to = &sides[count > 127 ? (backs -= 3) : (sidesUsed += 3) - 3];
    to[0] = *a, to[1] = *b, to[2] = *c;
}

/* A strip of a shadow volume (Shadow.c), at most STRIP corners, each a colour and a place. In steps, so that no number is read just after it was stored. */
enum { STRIP = 64 };
static void strip(const u32 *p, int n)
{
    s64 whole[STRIP][3];
    Side at[STRIP];
    u64 offset = reg(XYOFFSET);
    float left = BITS(offset, 0, 16) / 16.0f, top = BITS(offset, 32, 16) / 16.0f, within[4] = {shade[0], shade[1], shade[2], shade[3]};
    int i;

    for (i = 0; i < n; i++) {
        whole[i][0] = p[4 * i + 2] & 0xFFFF, whole[i][1] = p[4 * i + 2] >> 16, whole[i][2] = p[4 * i + 3];
    }
    for (i = 0; i < n; i++) {
        at[i] = sideAt(whole[i][0] / 16.0f, whole[i][1] / 16.0f, whole[i][2] / DEEPEST, left, top, within);
    }
    for (i = 2; i < n; i++) {
        side(&at[i - 2], &at[i - 1], &at[i], p[4 * i] & 255);
    }
    if (n > 2) {
        memcpy(shade, within, sizeof shade);
    }
}

/* For a picture larger than the PS2's. A layer begins and ends with the PS2's pixels, not half a one later: moving all by half a pixel, as add() does, is
 * right for models, but would leave out the first columns and lines here. And if it reads a drawn picture without making it smaller, it reads that one's own
 * pixels, or the picture would come out as coarse as the PS2's. */
/* the first copy that softening (gsb_antiAlias) makes, the picture at half its size, and the glow's (staticBlur.c), what glows at 256x128 */
static int halves(void)
{
    u64 tex0 = reg(TEX0), frame = reg(FRAME);

    return SMALLER && BITS(frame, 0, 9) == 0x140 && BITS(frame, 16, 6) == 4 && !BITS(regs[PRIM], 6, 1) && BITS(regs[PRIM], 4, 1) && (BITS(tex0, 0, 14) == 0x800 || BITS(tex0, 0, 14) == 0x2E00)
        && BITS(tex0, 14, 20) == (8 | 9 << 12 | 9 << 16) && BITS(reg(TEX1), 5, 1) && !(reg(TEST) & 0x4001);
}

static void layer(Vertex *a, Vertex *b, Vertex *p, Vertex *r, Vertex *ur, Vertex *dl, float half, int large)
{
    u64 offset = reg(XYOFFSET), tex0 = reg(TEX0);
    float x = BITS(offset, 0, 16) / 16.0f, y = BITS(offset, 32, 16) / 16.0f, acrossU, downV;
    int textured = BITS(regs[PRIM], 4, 1), now = 0, across, down;
    Target *from = textured && BITS(tex0, 20, 6) < 2 ? targetAt(BITS(tex0, 0, 14), BITS(tex0, 14, 6) * 64) : NULL;

    if (a->x == b->x || a->y == b->y) {
        return;
    }
    acrossU = (r->u - p->u) / (b->x - a->x), downV = (r->v - p->v) / (b->y - a->y);
    if (large || (a->x == floorf(a->x) && a->y == floorf(a->y) && b->x == floorf(b->x) && b->y == floorf(b->y))) {
        float to[4] = {ceilf(a->x - x) + x - 0.5f, ceilf(a->y - y) + y - 0.5f, ceilf(b->x - x) + x - 0.5f, ceilf(b->y - y) + y - 0.5f};
        p->u += (to[0] - a->x) * acrossU, p->v += (to[1] - a->y) * downV;
        r->u += (to[2] - b->x) * acrossU, r->v += (to[3] - b->y) * downV;
        a->x = to[0], a->y = to[1], b->x = to[2], b->y = to[3];
    }
    if (from && from->live && from->wide == WIDTH && from->page != 0x142 && ((fabsf(acrossU) < 1.01f && fabsf(downV) < 1.01f) || halves())) {
        across = 1 << BITS(tex0, 26, 4), down = 1 << BITS(tex0, 30, 4);
        across = across < WIDTH ? across : WIDTH, down = down < from->height ? down : from->height;
        float wider = (float)ACROSS(across, WIDTH) / across, higher = (float)(from->height == SHOWN ? down * SHOWN_H / SHOWN : DOWN(down, WIDTH)) / down;
        p->u = (p->u + half) * wider - half, r->u = (r->u + half) * wider - half;
        p->v = (p->v + half) * higher - half, r->v = (r->v + half) * higher - half;
        now = 1;
    }
    ur->u = r->u, ur->v = p->v, dl->u = p->u, dl->v = r->v;
    if (now != fine && used != drawn) {
        draw(NULL);
    }
    fine = now;
}

static void kick(u64 xyz, int f, int show)
{
    static const u8 needs[8] = {1, 2, 2, 3, 3, 3, 2, 9};
    int prim = BITS(regs[PRIM], 0, 3), n = needs[prim], smooth = BITS(regs[PRIM], 3, 1);
    Vertex *v = &corner[corners < 3 ? corners : 2], *a = &corner[0], *b = &corner[1], *c = &corner[2], *last;
    u64 tex0 = reg(TEX0), color = regs[RGBAQ];
    float w = 1 << BITS(tex0, 26, 4), h = 1 << BITS(tex0, 30, 4), half = BITS(reg(TEX1), 5, 1) * 0.5f;
    int i;

    v->x = BITS(xyz, 0, 16) / 16.0f;
    v->y = BITS(xyz, 16, 16) / 16.0f;
    v->z = (f ? BITS(xyz, 32, 24) : xyz >> 32) / DEEPEST;
    if (BITS(regs[PRIM], 8, 1)) {
        v->q = 1;
        v->u = BITS(regs[UV], 0, 14) / 16.0f - half;
        v->v = BITS(regs[UV], 16, 14) / 16.0f - half;
    } else {
        union { u32 i; float f; } s = {regs[ST]}, t = {regs[ST] >> 32}, q = {color >> 32};
        v->q = BITS(regs[PRIM], 4, 1) ? q.f : 1;
        v->u = s.f * w - half * v->q;
        v->v = t.f * h - half * v->q;
    }
    for (i = 0; i < 4; i++) {
        v->color[i] = BITS(regs[PRIM], 4, 1) && BITS(tex0, 35, 2) == 1 && (i < 3 || BITS(tex0, 34, 1)) ? 128 : color >> 8 * i;
    }
    if (BITS(regs[PRIM], 4, 1) && BITS(tex0, 35, 2) > 1 && !v->color[3]) {
        v->color[3] = 128; /* highlight with alpha 0: the texture's alpha alone */
    }
    if (++corners < n) {
        return;
    }
    last = &corner[n - 1];
    if (show && counted()) {
        u64 offset = reg(XYOFFSET);
        float left = BITS(offset, 0, 16) / 16.0f, top = BITS(offset, 32, 16) / 16.0f;
        if (prim < 3 || prim > 5) {
            NOT_YET("a shadow volume that is not of triangles");
        } else {
            Side s[3];
            for (i = 0; i < 3; i++) {
                s[i] = sideAt(corner[i].x, corner[i].y, corner[i].z, left, top, shade);
            }
            side(&s[0], &s[1], &s[2], last->color[0]);
        }
    } else if (show && used + 4 <= VERTICES) {
        switch (prim) {
        case 0: { /* the nearest pixel */
            int x = a->x + 0.5f, y = a->y + 0.5f;
            add(x, y, a, a), add(x + 1, y, a, a), add(x + 1, y + 1, a, a), add(x, y + 1, a, a);
            break;
        }
        case 1:
        case 2: {
            float dx = b->x - a->x, dy = b->y - a->y, sx, sy;
            int flat = dx * dx >= dy * dy;
            sx = flat ? 0 : 0.5f, sy = flat ? 0.5f : 0;
            add(a->x - sx, a->y - sy, a, smooth ? a : b), add(b->x - sx, b->y - sy, b, b);
            add(b->x + sx, b->y + sy, b, b), add(a->x + sx, a->y + sy, a, smooth ? a : b);
            break;
        }
        case 6: {
            Vertex p = *a, r = *b;
            p.z = b->z, p.q = r.q = 1;
            p.u /= a->q, p.v /= a->q, r.u /= b->q, r.v /= b->q;
            Vertex ur = r, dl = p;
            ur.v = p.v, dl.v = r.v;
            float size = (b->x - a->x) * (b->y - a->y);
            if (SMALLER) {
                layer(a, b, &p, &r, &ur, &dl, half, fabsf(size) > WIDTH * HEIGHT / 8);
            }
            if (used > drawn && fabsf(size) > WIDTH * HEIGHT / 8 && !BITS(regs[PRIM], 4, 1) && BITS(regs[PRIM], 6, 1) && BITS(reg(ALPHA), 0, 8) == 0x44) {
                draw(NULL); /* a fade over a haze: it must see the haze, and each alone is quicker (color.fp) */
            }
            area = size > area ? size : -size > area ? -size : area;
            add(a->x, a->y, &p, b), add(b->x, a->y, &ur, b), add(b->x, b->y, &r, b), add(a->x, b->y, &dl, b);
            break;
        }
        default:
            add(a->x, a->y, a, smooth ? a : last), add(b->x, b->y, b, smooth ? b : last);
            add(c->x, c->y, c, last), add(c->x, c->y, c, last);
        }
    }
    corners = 0;
    if (prim == 2) {
        *a = *b, corners = 1;
    } else if (prim == 4) {
        *a = *b, *b = *c, corners = 2;
    } else if (prim == 5) {
        *b = *c, corners = 2;
    }
}

static void set(int r, u64 value)
{
    if (r == XYZ2 || r == XYZF2 || r == XYZ3 || r == XYZF3) {
        kick(value, r == XYZF2 || r == XYZF3, r < XYZF3);
        return;
    }
    if (r == PRIM) {
        corners = 0;
        if (value & 0x20) {
            NOT_YET("fog");
        }
        if ((regs[PRIM] ^ value) & 0x3F0) {
            draw(NULL);
        }
    } else if (r > UV && regs[r] != value && r < BITBLTBUF) {
        draw(NULL); /* what came before, with the old value */
    }
    regs[r] = value;
    if (r == TRXDIR && value) { /* a copy inside the GS's memory */
        u64 way = regs[BITBLTBUF];
        u32 from = BITS(way, 0, 14), to = BITS(way, 32, 14), psm = BITS(way, 24, 6);

        draw(NULL);
        if (psm == 0x30 && from == 0x1800) {
            depthCopy = to; /* the depth buffer (ZBUF 0xC0); read back at once, see fog() */
        } else if (psm != 0x14 || from != to || from - depthCopy >= 0xE00) { /* those move its bits 16-23 up to 24-31 */
            NOT_YET("copies inside the GS's memory");
        }
    }
}

/* ---- models ---- */

static struct { int program, routine; u32 unpack; const float *data, *matrix; } vector; /* what the vector unit would run, and what was last sent to it */

/* The vertices at this address are new ones (Packet.c, RegistPacket.c). The list before may still be on its way: it does not use these, as the game
 * has two of each that changes, but it can move models[] around meanwhile. So this only sets a mark, which does no harm in a wrong place. */
void gsForgetModel(u32 data)
{
    int i;
    __sync_synchronize(); /* the vertices first */
    for (i = data / 16 % MODELS; models[i].data; i = (i + 1) % MODELS) {
        if (models[i].data == data) {
            models[i].old = 1;
        }
    }
}

/* Packet.c's vertices: parts of up to 192 quadwords, each with a tag for the GS and strips of place, (normal), texture place, colour */
static void copy(Model *m, const u32 *from, int quads)
{
    const u32 *p, *end = from + 4 * quads;
    volatile u64 *to;
    u16 *index;
    u32 bytes;
    int n = 0, vertices = 0, i, j, size, each = 0, cloth = vector.program == 4;

    /* cloth: a colour after the tag, and a command after each strip */
    for (p = from; p < end && (p[3] >> 24 & 0x7F) == 0x6C; p += 4 * (BITS(p[3], 16, 8) + 1 + cloth)) {
        n = p[4] & 0x7FFF;
        vertices += n;
        each = n ? (BITS(p[3], 16, 8) - 1 - cloth) / n : 0;
        m->perVertex = cloth ? 6 : each;
        m->prim = BITS(p[5], 15, 11);
    }
    m->count = 0;
    if (!vertices) {
        return;
    }
    if (vertices > 65536) {
        NOT_YET("a model with over 65536 vertices");
        return;
    }
    size = m->perVertex >= 5 ? sizeof(BodyVertex) : sizeof(ModelVertex);
    bytes = (vertices * size + 3 * vertices * sizeof *index + 127) & ~127;
    if (bytes > m->room) {
        if (modelUsed + bytes > MODEL_BYTES) {
            NOT_YET("memory for models full");
            return;
        }
        m->vertices = modelUsed, m->room = bytes;
        modelUsed += bytes;
    }
    m->alpha[0] = 255, m->alpha[1] = 0, m->colors = 0;
    to = (u64 *)(modelBytes + m->vertices);
    index = (u16 *)(modelBytes + m->vertices + vertices * size);
    m->indices = m->vertices + vertices * size;
    for (i = 0, p = from; p < end && (p[3] >> 24 & 0x7F) == 0x6C; p += 4 * (BITS(p[3], 16, 8) + 1 + cloth)) {
        const float *v = (float *)p + 8 + 4 * cloth;
        int strip = 0;

        for (n = p[4] & 0x7FFF; n; n--, i++, v += 4 * each) {
            const float *st = v + 4 * each - (cloth ? 4 : 8), *color = cloth ? (float *)p + 8 : st + 4;
            union { BodyVertex b; ModelVertex v; u64 parts[7]; } new = {{{v[0], v[1], v[2], st[0], st[1], {color[0], color[1], color[2], color[3]}, {0, 0, 0, 0}}}};

            widen(m->alpha, new.v.color[3]);
            if (!i) {
                memcpy(m->color, new.v.color, 4);
            }
            m->colors |= memcmp(m->color, new.v.color, 4) != 0;
            if (each > 3 - cloth) {
                memcpy(new.v.normal, v + 4, 16);
            }
            if (m->perVertex == 5) { /* the bones' places in VU1's memory, after 16 quadwords */
                new.v.normal[3] = 1;
                new.b.bones[0] = ((s32 *)v)[8] - 16, new.b.bones[1] = v[9], new.b.bones[2] = ((s32 *)v)[10] - 16, new.b.bones[3] = v[11];
            }
            if (cloth) {
                new.b.bones[0] = new.b.bones[2] = 240, new.b.bones[1] = 1, new.b.bones[3] = 0;
                if (each == 2) { /* no light, see model() */
                    new.v.normal[3] = 1;
                }
            }
            for (j = 0; j < size / 8; j++) {
                *to++ = new.parts[j];
            }
            strip = !cloth && st[3] < 1 ? 1 : strip + 1; /* 0 marks the first of a strip */
            if (strip > 2) {
                for (j = 2; j >= 0; j--) {
                    ((volatile u16 *)index)[m->count++] = i - j;
                }
            }
        }
    }
}

static void model(const u32 *data, int quads)
{
    u32 at = (u32)(u64)data;
    int i, way = vector.routine;
    float place[2] = {numbers[22][0], numbers[22][1]}, light[8][4];
    Model *m, moved;

    if (vector.program < 1 || vector.program > 4) {
        NOT_YET("particles");
        return;
    }
    for (i = at / 16 % MODELS; models[i].data && models[i].data != at; i = (i + 1) % MODELS) {
    }
    m = &models[i];
    if (!m->data) {
        if (++modelCount > MODELS / 2) { /* start over; the RSX is not using them, see sceDmaSend */
            memset(models, 0, sizeof models);
            modelCount = 1, modelUsed = 0;
            m = &models[at / 16 % MODELS];
        }
        m->data = at, m->old = 1;
    }
    if (m->old || (vector.program == 4 && m->list != screenSent)) { /* the game writes cloth again for each picture */
        m->list = screenSent, m->old = 0;
        u64 began = ticks();
        copy(m, data, quads);
        gsWork.modelTime += ticks() - began, gsWork.models++;
        rsxInvalidateVertexCache(rsx);
    }
    if (!m->count) {
        return;
    }
    if (m->perVertex != vector.program + 2) {
        NOT_YET("a model whose vertices do not fit the program");
        return;
    }
    if (vector.program == 4) {
        numbers[23][0] = way != 24, numbers[23][1] = 0, numbers[23][2] = way == 24;
        numbers[24][0] = 1;
        if (way == 20) { /* no light: 1 for all colours */
            memcpy(light, numbers[4], sizeof light);
            memset(numbers[4], 0, sizeof light);
            numbers[7][3] = numbers[11][0] = numbers[11][1] = numbers[11][2] = 1;
            numbersNew = 1;
        }
    } else if (vector.program == 3) {
        numbers[23][0] = way == 20, numbers[23][1] = way == 22, numbers[23][2] = way == 24;
        numbers[24][0] = way == 24 ? solid : 1;
        if (way != 24) {
            numbers[22][0] = numbers[22][1] = 0;
        }
    } else {
        numbers[23][0] = vector.program == 2 && (way == 32 || way == 36);
        numbers[23][1] = vector.program == 2 && way == 34;
        numbers[23][2] = vector.program == 1 || way == 38;
        numbers[24][0] = way != 38;
        numbers[24][1] = way == 38;
    }
    numbers[24][2] = 1;
    set(PRIM, m->prim);
    draw(NULL);
    moved = *m;
    moved.vertices += modelBytesAt, moved.indices += modelBytesAt;
    draw(&moved);
    numbers[22][0] = place[0], numbers[22][1] = place[1];
    if (vector.program == 4 && way == 20) {
        memcpy(numbers[4], light, sizeof light);
        numbersNew = 1;
    }
}

/* ---- the lists: DMA tags, codes for the vector interface (VIF), packets for the GS ---- */

static struct {
    u32 left; /* quadwords of a packet that still come */
    u32 part[4], have; /* the start of a quadword, when it is spread over two tags */
    u64 tag, regs;
    u32 loops, reg, pixels;
    u32 skip; /* words for the vector unit */
} gif;

static void next(void)
{
    if (++gif.reg == (BITS(gif.tag, 60, 4) ? BITS(gif.tag, 60, 4) : 16)) {
        gif.reg = 0;
        gif.loops--;
    }
}

static void quadword(const u32 *p)
{
    u64 low = (u64)p[1] << 32 | p[0], high = (u64)p[3] << 32 | p[2];

    if (gif.pixels) {
        if (gif.loops-- == gif.pixels) { /* the first */
            u64 to = regs[BITBLTBUF];
            if (!regs[TRXDIR]) {
                draw(NULL);
                overwritten(BITS(to, 32, 14));
                uploads[BITS(to, 32, 14)] = (Upload){(u32)(u64)p, BITS(regs[TRXREG], 0, 12), BITS(regs[TRXREG], 32, 12), BITS(to, 56, 6)};
                lastTexture = NULL;
            }
            if (regs[TRXPOS] || p == gif.part) {
                NOT_YET("a picture sent in parts");
            }
        }
        if (!gif.loops) {
            gif.pixels = 0;
        }
        return;
    }
    if (!gif.loops) {
        gif.tag = low, gif.regs = high;
        gif.loops = BITS(low, 0, 15), gif.reg = 0;
        if (BITS(low, 46, 1) && gif.loops) {
            set(PRIM, BITS(low, 47, 11));
        }
        if (BITS(low, 58, 2) >= 2) {
            gif.pixels = gif.loops;
        }
        return;
    }
    if (BITS(gif.tag, 58, 2) == 1) { /* REGLIST: two registers in each quadword */
        int i;
        for (i = 0; i < 2 && gif.loops; i++) {
            set(BITS(gif.regs, 4 * gif.reg, 4), i ? high : low);
            next();
        }
        return;
    }
    switch (BITS(gif.regs, 4 * gif.reg, 4)) {
    case 0xE: set(p[2] & 0xFF, low); break;
    case PRIM: set(PRIM, low & 0x7FF); break;
    case RGBAQ: set(RGBAQ, (regs[RGBAQ] >> 32 << 32) | (p[0] & 255) | (p[1] & 255) << 8 | (p[2] & 255) << 16 | (u64)(p[3] & 255) << 24); break;
    case ST: regs[ST] = low, regs[RGBAQ] = (u64)p[2] << 32 | (u32)regs[RGBAQ]; break;
    case UV: set(UV, (p[0] & 0x3FFF) | (p[1] & 0x3FFF) << 16); break;
    case XYZF2: set(p[3] >> 15 & 1 ? XYZF3 : XYZF2, (p[0] & 0xFFFF) | (p[1] & 0xFFFF) << 16 | (u64)(p[2] >> 4 & 0xFFFFFF) << 32); break;
    case XYZ2: set(p[3] >> 15 & 1 ? XYZ3 : XYZ2, (p[0] & 0xFFFF) | (p[1] & 0xFFFF) << 16 | (u64)p[2] << 32); break;
    case 0xF: break;
    default: set(BITS(gif.regs, 4 * gif.reg, 4), low);
    }
    next();
}

static void vif(const u32 *p, u32 words);

static int whole(float f) { return f >= 2147483647.0f ? 0x7FFFFFFF : f <= -2147483648.0f ? (int)0x80000000 : (int)f; }

/* vusrc/particle.vsm, START_PARTICLE: a sprite for each particle that is alive and wholly in the window (Primitive.h, PrimParticleObj from num on) */
static void particles(const u32 *data, const float *m)
{
    const float (*v)[4] = (void *)data, *low = v[3], *high = v[4], *size = v[5], *lens = m + 16;
    int n, i, j;

    set(PRIM, BITS(data[5], 15, 11));
    draw(NULL);
    for (n = data[0], v += 6; n > 0; n--, v += 2) { /* place, size; texture place, brightness, alpha */
        float p[4], half[2], x[2], y[2];

        for (i = 0; i < 4; i++) {
            p[i] = m[i] * v[0][0] + m[4 + i] * v[0][1] + m[8 + i] * v[0][2] + m[12 + i];
        }
        for (i = 0; i < 2; i++) {
            half[i] = (lens[i] * size[0] + lens[4 + i]) * v[0][3] + lens[12 + i];
        }
        for (i = 0; i < 2; i++) {
            x[i] = (i ? p[0] + half[0] : p[0] - half[0]) / p[3];
            y[i] = (i ? p[1] + half[1] : p[1] - half[1]) / p[3];
        }
        if (v[1][3] == 0 || !(p[3] > low[3] && p[3] < high[3] && x[0] > low[0] && x[0] < high[0] && x[1] > low[0] && x[1] < high[0]
                              && y[0] > low[1] && y[0] < high[1] && y[1] > low[1] && y[1] < high[1])) {
            continue;
        }
        for (j = 0; j < 2; j++) {
            union { float f; u32 i; } s = {v[1][0] + j * size[1]}, t = {v[1][1] + j * size[2]};
            u32 light = whole(v[1][2]) & 255;
            regs[RGBAQ] = (u64)0x3F800000 << 32 | (whole(v[1][3]) & 255u) << 24 | light << 16 | light << 8 | light;
            regs[ST] = (u64)t.i << 32 | s.i;
            set(XYZ2, (u64)(u32)whole(p[2] / p[3] * 16) << 32 | (whole(y[j] * 16) & 0xFFFF) << 16 | (whole(x[j] * 16) & 0xFFFF));
        }
    }
    area = 0; /* they lie over each other, so exact.fp, with its one copy of the picture, cannot do them */
    draw(NULL);
}

/* the vector unit is told to start a routine (the entry tables in vusrc) */
static void routine(int n)
{
    const float *data = vector.data;

    if (n == 0 && data) { /* registers for the GS, on their own way: a packet that is still coming on the other one waits */
        const u32 *p = (u32 *)data;
        typeof(gif) other = gif;
        int left = 191;

        memset(&gif, 0, sizeof gif);
        do {
            quadword(p);
            p += 4;
        } while (--left && (gif.loops || !BITS(gif.tag, 15, 1)));
        gif = other;
    } else if (n == 16 && data && vector.program == 5) {
        vector.matrix = data;
    } else if (n == 2 && data) {
        numbers[22][0] = data[0], numbers[22][1] = data[1];
    } else if (n == 16 && data && (vector.program == 1 || vector.program == 2)) {
        memcpy(numbers[0], data, 64);
        memcpy(numbers[12], data + 32, 64);
        numbersNew = 1;
    } else if (n == 16 && data && vector.program == 3) {
        boneCount = ((u32 *)data)[0] - 1;
        solid = data[3];
        bones = data + 4;
        memcpy(numbers[0], common[4], 64);
        numbersNew = 1;
    } else if (n == 16 && data && vector.program == 4) {
        memcpy(numbers[0], data, 64);
        numbersNew = 1;
    } else if (n == 18 && data && vector.program >= 2 && vector.program <= 4) {
        memcpy(numbers[4], data, 128);
        numbersNew = 1;
    } else if (n >= 20) {
        vector.routine = n;
    }
}

static void vif(const u32 *p, u32 words)
{
    const u32 *end = p + words;

    while (p < end) {
        if (gif.left) {
            if (gif.have || end - p < 4) {
                gif.part[gif.have++] = *p++;
                if (gif.have == 4) {
                    gif.have = 0;
                    gif.left--;
                    quadword(gif.part);
                }
            } else if (gif.pixels && gif.loops < gif.pixels) { /* the rest of a picture */
                u32 n = (end - p) / 4;
                n = n < gif.left ? n : gif.left;
                n = n < gif.loops ? n : gif.loops;
                p += 4 * n, gif.left -= n, gif.loops -= n;
                if (!gif.loops) {
                    gif.pixels = 0;
                }
            } else if (counting && gif.loops && gif.regs == 0x51 && BITS(gif.tag, 58, 6) == 9 && regs[PRIM] == 0x144 && !corners && gif.loops <= STRIP
                       && gif.loops <= gif.left && (end - p) / 4 >= gif.loops && counted()) { /* RGBAQ and XYZ2 in turns; the next one says PRIM again */
                strip(p, gif.loops);
                gif.left -= gif.loops, p += 4 * gif.loops, gif.loops = 0;
                regs[RGBAQ] = (u64)p[-3] << 32 | p[-4];
            } else {
                gif.left--;
                quadword(p);
                p += 4;
            }
        } else if (gif.skip) {
            u32 n = end - p < gif.skip ? end - p : gif.skip;
            if (vector.unpack >> 24 == 0x6C && n == gif.skip) { /* its data, whole and in one place (every second texture's: 8 bytes off a quadword) */
                if (BITS(vector.unpack, 15, 1)) {
                    vector.data = (float *)p;
                } else if (BITS(vector.unpack, 0, 24) == 0x100000) { /* gsb_MakeCommonMatrix */
                    memcpy(common, p, sizeof common);
                    memcpy(numbers[22], common[2], 8);
                    memcpy(numbers[16], common[12], 64);
                    numbersNew = 1;
                }
            }
            vector.unpack = 0;
            p += n, gif.skip -= n;
        } else {
            u32 code = *p++, command = code >> 24 & 0x7F, n = BITS(code, 16, 8) ? BITS(code, 16, 8) : 256;
            if (command == 0x50 || command == 0x51) { /* DIRECT */
                gif.left = BITS(code, 0, 16) ? BITS(code, 0, 16) : 65536;
            } else if (command == 0x14 || command == 0x15) {
                routine(BITS(code, 0, 16));
            } else if (command == 0x17 && vector.program == 5 && vector.data && vector.matrix) { /* MSCNT: on to START_PARTICLE */
                particles((u32 *)vector.data, vector.matrix);
            } else if (command >= 0x60) { /* UNPACK */
                vector.data = NULL, vector.unpack = code;
                gif.skip = (n * ((32 >> (command & 3)) * ((command >> 2 & 3) + 1)) + 31) / 32;
            } else if (command == 0x4A) { /* a program */
                gif.skip = 2 * n;
            } else if (command == 0x20) {
                gif.skip = 1;
            } else if (command == 0x30 || command == 0x31) {
                gif.skip = 4;
            }
        }
    }
}

static void start(void)
{
    int i;
    void *body;
    u32 size;

    for (i = 0; i < 12; i++) {
        rsxAddressToOffset(rsxMemalign(128, PICTURE_W * DOWN(512, WIDTH) * 4), &spare[i]);
    }
    if ((body = rsxMemalign(128, 1024 * 1024 * 4))) {
        rsxAddressToOffset(body, &largeAt);
    }
    vertices = rsxMemalign(128, VERTICES * sizeof *vertices);
    rsxAddressToOffset(vertices, &verticesAt);
    modelBytes = rsxMemalign(128, MODEL_BYTES);
    rsxAddressToOffset(modelBytes, &modelBytesAt);
    rsxVertexProgramGetUCode((rsxVertexProgram *)body_vp, &body, &size);
    for (i = 0; i < size / 4; i += 4) {
        if (BITS(((u32 *)body)[i + 1], 12, 9) >= 27) {
            ((u32 *)body)[i + 3] |= 2; /* add A0.x to the number's place */
        }
    }
    targets[0] = (Target){0x40, WIDTH, HEIGHT, pictureAt, 1};
    targets[1] = (Target){0, WIDTH, SHOWN, shownAt, 1};
    for (i = 0; i < (int)(sizeof programs / sizeof *programs); i++) {
        rsxFragmentProgram *fp = (rsxFragmentProgram *)programs[i];
        void *code, *to = rsxMemalign(64, 4096);
        u32 bytes;
        fp->fp_control |= 0x40; /* the result is in R0; cgcomp's assembler leaves this out */
        rsxFragmentProgramGetUCode(fp, &code, &bytes);
        rsxAddressToOffset(to, &programAt[i]);
        memcpy(to, code, bytes);
    }
}

/* the whole frame, on the thread for it (screen.c) */
void gsList(u32 at)
{
    static const float still[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    u32 back[2], bytes;
    int depth = 0, more = 1;

    if (!vertices) {
        start();
    }
    memset(&gsWork, 0, sizeof gsWork);
    gsWork.wait = ticks();
    screenWait(); /* the last list still uses the vertices */
    gsWork.wait = ticks() - gsWork.wait;
    if (modelUsed > MODEL_BYTES / 4 * 3) { /* earlier rooms' models: start over while the RSX uses none */
        memset(models, 0, sizeof models);
        modelCount = modelUsed = 0;
    }
    effectsNew();
    showKinds();
    used = drawn = sprinkled = marked = counting = shadowCount = 0;
    sidesUsed = sidesDrawn = 0;
    backs = backsDrawn = SIDES;
    target = &targets[0];
    depthCopy = 0;
    memset(&gif, 0, sizeof gif);
    vector.data = vector.matrix = NULL;
    boneCount = 0;
    numbersNew = 1;
    /* what the PS2's buffer swap sets */
    regs[FRAME] = 0x40 | 8 << 16;
    regs[ZBUF] = 0x300000C0;
    regs[XYOFFSET] = (2048 - WIDTH / 2) << 4 | (u64)(2048 - HEIGHT / 2) << 36;
    regs[SCISSOR] = (WIDTH - 1) << 16 | (u64)(HEIGHT - 1) << 48;
    regs[TEST] = 0x50000;
    regs[COLCLAMP] = 1;

    screenRoom();
    rsxSetCullFaceEnable(rsx, GCM_FALSE);
    mode(0);
    rsxLoadVertexProgramParameterBlock(rsx, 267, 4, still); /* the bone for cloth, after 60 real ones */
    for (bytes = 2; bytes < 7; bytes++) {
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0 + bytes, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    }
    rsxInvalidateVertexCache(rsx);

    while (more) {
        u64 tag = HALVES(*(u64 *)(u64)at);
        u32 n = BITS(tag, 0, 16), address = BITS(tag, 32, 31), data = at + 16, next = data + 16 * n;

        switch (BITS(tag, 28, 3)) {
        case 0: data = address, next = 0, more = 0; break;
        case 2: next = address; break;
        case 3:
        case 4: data = address, next = at + 16; break;
        case 5:
            if (address < 16) { /* a program of the vector unit (MicroCode.c) */
                vector.program = address;
            } else {
                back[depth++ & 1] = next, next = address;
            }
            break;
        case 6: more = depth > 0, next = more ? back[--depth & 1] : 0; break;
        case 7: more = 0; break;
        }
        vif((u32 *)(u64)(at + 8), 2);
        if (BITS(tag, 28, 3) == 3 && n > 2 && ((u32 *)(u64)data)[4 * n - 4] == 0x17000000) {
            model((u32 *)(u64)data, n);
        } else {
            vif((u32 *)(u64)data, 4 * n);
        }
        at = next;
    }
    draw(NULL);
    effectsFlush();
    mark(0xFF, 0);
    rsxSetReferenceCommand(rsx, ++screenSent);
    rsxFlushBuffer(rsx);
}
