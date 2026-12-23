/*
 * What the PS2's graphics chip (GS) is told, done by the RSX.
 *
 * The game builds lists of register writes for the GS (DisplayList.c, GifPacket.c). At the end of a frame it sends them here instead: the
 * registers become RSX state, points, lines, triangles and sprites become quads, and pictures sent to the GS's memory become RSX textures when
 * they are first used. Each pixel is worked out in gs.fp. What the vector unit (VU1) would draw is left out: stages 3 and 4.
 *
 * Built like screen.c: the PS3 library's headers and 8-byte pointers. Addresses of the game have 4 bytes, here u32.
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <rsx/rsx.h>
#include "shaders.h"

enum { WIDTH = 512, HEIGHT = 448, VERTICES = 1 << 17, TEXTURES = 1024 };
enum { /* registers; those for the second context follow at + 1 */
    PRIM, RGBAQ, ST, UV, XYZF2, XYZ2, TEX0, CLAMP = 8, XYZF3 = 0xC, XYZ3, TEX1 = 0x14, XYOFFSET = 0x18, TEXA = 0x3B, SCISSOR = 0x40, ALPHA = 0x42,
    TEST = 0x47, PABE = 0x49, FBA = 0x4A, FRAME = 0x4C, ZBUF = 0x4E, BITBLTBUF = 0x50, TRXPOS, TRXREG, TRXDIR
};
#define HALVES(x) ((x) >> 32 | (x) << 32) /* the game stores 8-byte numbers with the low half first */
#define BITS(x, at, n) ((u32)((x) >> (at)) & ((1u << (n)) - 1))
#define NOT_YET(what) do { static int said; if (!said++) write(1, "GS, not yet: " what "\n", sizeof "GS, not yet: " what); } while (0)

typedef struct { float x, y, z, u, v, q; u8 color[4]; u32 none; } __attribute__((aligned(8))) Vertex; /* 32 bytes, see add() */
typedef struct { u32 image, w, h, psm; } Upload;
typedef struct { u32 image, palette, sum, look, texa; void *pixels; gcmTexture t; } Texture;

extern gcmContextData *rsx; /* screen.c */
extern void screenRoom(void);
extern void screenWait(void);
extern u32 screenSent;

static u64 regs[256];
static Upload uploads[1 << 14]; /* by place in the GS's memory */
static Texture textures[TEXTURES];
static int textureCount;
static Vertex *vertices, corner[3];
static u32 verticesAt, programAt;
static int used, drawn, corners;

static inline u64 reg(int r) { return regs[r + BITS(regs[PRIM], 9, 1)]; }

/* ---- textures ---- */

/* 4 bytes in memory: red, green, blue, alpha */
static inline u32 argb(u32 rgba) { return rgba >> 8 | rgba << 24; }

static inline u32 color16(const u8 *p, u64 texa)
{
    u32 c = p[0] | p[1] << 8, a = c >> 15 ? BITS(texa, 32, 8) : !c && BITS(texa, 15, 1) ? 0 : BITS(texa, 0, 8);
    return a << 24 | (c & 31) << 19 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 3;
}

static void convert(u32 *out, int w, int h, const Upload *up, u64 tex0, u32 palette)
{
    const u8 *in = (u8 *)(u64)up->image;
    u32 colors[256];
    int x, y, i, psm = BITS(tex0, 20, 6), n = psm == 0x14 ? 16 : 256;

    for (i = 0; palette && i < n; i++) {
        int at = n == 16 ? i + BITS(tex0, 56, 5) * 16 : (i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1;
        colors[i] = BITS(tex0, 51, 4) ? color16((u8 *)(u64)palette + 2 * at, regs[TEXA]) : argb(((u32 *)(u64)palette)[at]);
    }
    for (y = 0; y < h && y < up->h; y++) {
        for (x = 0; x < w && x < up->w; x++) {
            i = y * up->w + x;
            out[y * w + x] = psm == 0x14 ? colors[in[i >> 1] >> (i & 1) * 4 & 15] : psm == 0x13 ? colors[in[i]] : psm == 0 ? argb(((u32 *)in)[i])
                           : psm == 1 ? BITS(regs[TEXA], 0, 8) << 24 | in[3 * i] << 16 | in[3 * i + 1] << 8 | in[3 * i + 2]
                                      : color16(in + 2 * i, regs[TEXA]);
        }
    }
}

/* the picture at this address is a new one (Texture.c) */
void gsForget(u32 image)
{
    int i;
    for (i = 0; i < textureCount; i++) {
        if (textures[i].image == image) {
            textures[i].image = 0; /* its memory is used again by the next of the same size */
        }
    }
}

static gcmTexture *texture(u64 tex0)
{
    Upload *up = &uploads[BITS(tex0, 0, 14)];
    int w = 1 << BITS(tex0, 26, 4), h = 1 << BITS(tex0, 30, 4), psm = BITS(tex0, 20, 6), i, old = -1;
    u32 palette = psm == 0x13 || psm == 0x14 ? uploads[BITS(tex0, 37, 14)].image : 0, sum = 0, look = BITS(tex0, 20, 14) | BITS(tex0, 51, 10) << 14;
    Texture *t;

    if (!up->image || up->psm != psm || (psm > 2 && !palette)) {
        NOT_YET("a texture that was drawn, or stored in another way");
        return NULL;
    }
    for (i = 0; palette && i < uploads[BITS(tex0, 37, 14)].w * uploads[BITS(tex0, 37, 14)].h; i++) {
        sum = (sum << 5 | sum >> 27) * 0x9E3779B1 + ((u32 *)(u64)palette)[BITS(tex0, 51, 4) ? i / 2 : i]; /* palettes can move */
    }
    for (i = 0; i < textureCount; i++) {
        t = &textures[i];
        if (t->image == up->image && t->palette == palette && t->look == look && t->sum == sum && (!psm || t->texa == (u32)(regs[TEXA] ^ regs[TEXA] >> 32))) {
            return &t->t;
        }
        if (!t->image && t->t.width == w && t->t.height == h) {
            old = i;
        }
    }
    if (old < 0 && textureCount == TEXTURES) {
        NOT_YET("more than 1024 textures");
        return NULL;
    }
    t = &textures[old < 0 ? textureCount : old];
    if (old < 0) {
        t->pixels = rsxMemalign(128, w * h * 4);
        if (!t->pixels) {
            NOT_YET("RSX memory full");
            return NULL;
        }
        textureCount++;
        t->t.format = 0x80 | GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN; /* 0x80: PSL1GHT leaves it out */
        t->t.mipmap = 1;
        t->t.dimension = GCM_TEXTURE_DIMS_2D;
        t->t.remap = 0xaae4; /* each colour from itself */
        t->t.width = w;
        t->t.height = h;
        t->t.depth = 1;
        t->t.location = GCM_LOCATION_RSX;
        t->t.pitch = w * 4;
        rsxAddressToOffset(t->pixels, &t->t.offset);
    }
    t->image = up->image, t->palette = palette, t->sum = sum, t->look = look, t->texa = regs[TEXA] ^ regs[TEXA] >> 32;
    memset(t->pixels, 0, w * h * 4);
    convert(t->pixels, w, h, up, tex0, palette);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    return &t->t;
}

/* ---- drawing ---- */

/* the blend (A - B) * C + D, as this pixel * factor + the picture's * the RSX's own factor; the first is done in gs.fp */
static void blend(float *factor)
{
    u64 a = reg(ALPHA);
    int A = BITS(a, 0, 2), B = BITS(a, 2, 2), C = BITS(a, 4, 2), D = BITS(a, 6, 2), fix = BITS(a, 32, 8);
    int src = (A == 0) - (B == 0), dst = (A == 1) - (B == 1), into;
    u32 one = fix > 127 ? 255 : (fix * 255 + 64) / 128;

    factor[0] = 0, factor[1] = 128;
    rsxSetBlendEnable(rsx, BITS(regs[PRIM], 6, 1));
    if (!BITS(regs[PRIM], 6, 1)) {
        return;
    }
    if (regs[PABE] & 1) {
        NOT_YET("blending by pixel (PABE)");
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
    rsxSetBlendFunc(rsx, GCM_ONE, into, GCM_ONE, GCM_ZERO);
    rsxSetBlendEquation(rsx, src < 0 && D != 0 ? GCM_FUNC_REVERSE_SUBTRACT : GCM_FUNC_ADD, GCM_FUNC_ADD);
}

static void draw(void)
{
    static const u32 alphaTests[8] = {GCM_NEVER, GCM_ALWAYS, GCM_LESS, GCM_LEQUAL, GCM_EQUAL, GCM_GEQUAL, GCM_GREATER, GCM_NOTEQUAL};
    static const u32 others[8] = {GCM_ALWAYS, GCM_NEVER, GCM_GEQUAL, GCM_GREATER, GCM_NOTEQUAL, GCM_LESS, GCM_LEQUAL, GCM_EQUAL};
    static gcmTexture *plain;
    u64 test = reg(TEST), frame = reg(FRAME), box = reg(SCISSOR), clamp = reg(CLAMP), tex0 = reg(TEX0);
    int first = drawn, textured = BITS(regs[PRIM], 4, 1), onAlpha = BITS(test, 0, 1), z = BITS(test, 16, 1) ? BITS(test, 17, 2) : 1, i;
    int depthOn = !BITS(reg(ZBUF), 32, 1), mask = 0, fail = BITS(test, 12, 2), ref = (BITS(test, 4, 8) * 255 + 64) / 128;
    float c[5][4] = {{1, 1, 0, 1 / 256.0f}, {0, 0, 1, 1}, {255, 0.5f, 1 / 255.0f, 1 / 128.0f}, {0, 0, 1, 0}, {0, 128, 16, 1 / 16.0f}};
    gcmTexture *t = plain;

    drawn = used;
    if (first == used) {
        return;
    }
    if (BITS(frame, 0, 9) != 0x40) {
        NOT_YET("drawing somewhere else than the picture");
        return;
    }
    if (BITS(test, 14, 1)) {
        NOT_YET("the test of the picture's alpha");
    }
    if (textured) {
        if (!(t = texture(tex0))) {
            return;
        }
        for (i = 0; i < 2; i++) { /* across, down */
            int mode = BITS(clamp, 2 * i, 2), size = i ? t->height : t->width;
            c[0][i] = 1.0f / size;
            c[3][i] = mode == 0;
            c[1][i] = ((mode == 2 ? BITS(clamp, 4 + 20 * i, 10) : 0) + 0.5f) / size;
            c[1][2 + i] = ((mode == 2 ? BITS(clamp, 14 + 20 * i, 10) : size - 1) + 0.5f) / size;
            if (mode == 3) {
                NOT_YET("repeating a part of a texture");
            }
        }
        c[0][2] = BITS(reg(TEX1), 5, 1);
        if (!BITS(tex0, 34, 1)) {
            c[3][2] = 0, c[3][3] = 128;
        }
        if (BITS(tex0, 35, 2) > 1) {
            NOT_YET("highlights (TFX)");
        }
    } else if (!plain) { /* 128 in all colours: changes nothing */
        static Texture one;
        int n = 64;
        one.pixels = rsxMemalign(128, n);
        memset(one.pixels, 128, n);
        one.t = (gcmTexture){.format = 0x80 | GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN, .mipmap = 1, .dimension = GCM_TEXTURE_DIMS_2D,
                             .remap = 0xaae4, .width = 1, .height = 1, .depth = 1, .location = GCM_LOCATION_RSX, .pitch = n};
        rsxAddressToOffset(one.pixels, &one.t.offset);
        t = plain = &one.t;
    }
    screenRoom();
    blend(c[4]);
    for (i = 0; i < 5; i++) {
        rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX2 + i, c[i]);
    }
    rsxLoadTexture(rsx, 0, t);
    rsxTextureControl(rsx, 0, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
    rsxTextureFilter(rsx, 0, 0, GCM_TEXTURE_NEAREST, GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
    rsxTextureWrapMode(rsx, 0, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
    rsxSetScissor(rsx, BITS(box, 0, 11), BITS(box, 32, 11), BITS(box, 16, 11) - BITS(box, 0, 11) + 1, BITS(box, 48, 11) - BITS(box, 32, 11) + 1);
    rsxSetDepthTestEnable(rsx, GCM_TRUE); /* off would also stop writing */
    rsxSetDepthFunc(rsx, z == 0 ? GCM_NEVER : z == 1 ? GCM_ALWAYS : z == 2 ? GCM_GEQUAL : GCM_GREATER);
    for (i = 0; i < 4; i++) { /* bits that must not change: only whole colours */
        u32 keep = BITS(frame, 32 + 8 * i, 8);
        if (keep != 255) {
            mask |= i == 0 ? GCM_COLOR_MASK_R : i == 1 ? GCM_COLOR_MASK_G : i == 2 ? GCM_COLOR_MASK_B : GCM_COLOR_MASK_A;
        }
        if (keep && keep != 255) {
            NOT_YET("a mask for some bits of a colour");
        }
    }
    for (i = 0; i < (onAlpha && fail ? 2 : 1); i++) { /* second time: pixels that fail the alpha test, which still write colour or depth */
        rsxSetAlphaTestEnable(rsx, onAlpha);
        rsxSetAlphaFunc(rsx, (i ? others : alphaTests)[BITS(test, 1, 3)], ref);
        rsxSetDepthWriteEnable(rsx, depthOn && (!i || fail == 2));
        rsxSetColorMask(rsx, !i || fail == 1 ? mask : fail == 2 ? 0 : mask & ~GCM_COLOR_MASK_A);
        rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, first, used - first);
    }
}

static void add(float x, float y, const Vertex *v, const Vertex *flat)
{
    union { Vertex v; u64 parts[4]; } new = {*v};
    volatile u64 *to = (u64 *)&vertices[used++];
    u64 offset = reg(XYOFFSET);
    int i;

    memcpy(new.v.color, flat->color, 4);
    /* half a pixel more: the PS2's pixels have their middle on whole numbers */
    new.v.x = (x - BITS(offset, 0, 16) / 16.0f + 0.5f) / (WIDTH / 2) - 1;
    new.v.y = 1 - (y - BITS(offset, 32, 16) / 16.0f + 0.5f) / (HEIGHT / 2);
    for (i = 0; i < 4; i++) { /* the console stops at a write of 8 bytes to the RSX's memory that is not on a multiple of 8 */
        to[i] = new.parts[i];
    }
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
    v->z = (f ? BITS(xyz, 32, 24) : xyz >> 32 > 0xFFFFFF ? 0xFFFFFF : xyz >> 32) / 16777215.0f;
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
    if (++corners < n) {
        return;
    }
    if (show && used + 4 <= VERTICES) {
        last = &corner[n - 1];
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
            draw();
        }
    } else if (r > UV && regs[r] != value && r < BITBLTBUF) {
        draw(); /* what came before, with the old value */
    }
    regs[r] = value;
    if (r == TRXDIR && value) {
        NOT_YET("copies inside the GS's memory");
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
                draw();
                uploads[BITS(to, 32, 14)] = (Upload){(u32)(u64)p, BITS(regs[TRXREG], 0, 12), BITS(regs[TRXREG], 32, 12), BITS(to, 56, 6)};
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
            } else {
                gif.left--;
                quadword(p);
                p += 4;
            }
        } else if (gif.skip) {
            u32 n = end - p < gif.skip ? end - p : gif.skip;
            p += n, gif.skip -= n;
        } else {
            u32 code = *p++, command = code >> 24 & 0x7F, n = BITS(code, 16, 8) ? BITS(code, 16, 8) : 256;
            if (command == 0x50 || command == 0x51) { /* DIRECT */
                gif.left = BITS(code, 0, 16) ? BITS(code, 0, 16) : 65536;
            } else if (command >= 0x60) { /* UNPACK */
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
    rsxFragmentProgram *fp = (rsxFragmentProgram *)gs_fp;
    void *code, *to = rsxMemalign(64, 4096);
    u32 bytes;

    vertices = rsxMemalign(128, VERTICES * sizeof *vertices);
    rsxAddressToOffset(vertices, &verticesAt);
    fp->fp_control |= 0x40; /* the result is in R0; cgcomp's assembler leaves this out */
    rsxFragmentProgramGetUCode(fp, &code, &bytes);
    rsxAddressToOffset(to, &programAt);
    memcpy(to, code, bytes);
}

/* dl_Swap: the whole frame */
int sceDmaSend(void *channel, void *list)
{
    rsxVertexProgram *vp = (rsxVertexProgram *)quad_vp;
    u32 at = (u32)(u64)list, back[2], bytes;
    int depth = 0, more = 1;
    void *code;

    if (!rsx || !list) { /* none: the vector unit's programs, which the port does not have (DisplayP2O.c) */
        return 0;
    }
    if (!vertices) {
        start();
    }
    screenWait(); /* the last list still uses the vertices */
    used = drawn = 0;
    memset(&gif, 0, sizeof gif);
    /* what the PS2's buffer swap sets */
    regs[FRAME] = 0x40 | 8 << 16;
    regs[ZBUF] = 0x300000C0;
    regs[XYOFFSET] = (2048 - WIDTH / 2) << 4 | (u64)(2048 - HEIGHT / 2) << 36;
    regs[SCISSOR] = (WIDTH - 1) << 16 | (u64)(HEIGHT - 1) << 48;
    regs[TEST] = 0x50000;

    screenRoom();
    rsxVertexProgramGetUCode(vp, &code, &bytes);
    rsxLoadVertexProgram(rsx, vp, code);
    rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)gs_fp, programAt, GCM_LOCATION_RSX);
    rsxSetCullFaceEnable(rsx, GCM_FALSE);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, verticesAt, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0, 0, verticesAt + 12, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX1, 0, verticesAt + 24, sizeof(Vertex), 4, GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_RSX);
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
            if (address) { /* 0: a program of the vector unit (MicroCode.c) */
                back[depth++ & 1] = next, next = address;
            }
            break;
        case 6: more = depth > 0, next = more ? back[--depth & 1] : 0; break;
        case 7: more = 0; break;
        }
        vif((u32 *)(u64)(at + 8), 2);
        vif((u32 *)(u64)data, 4 * n);
        at = next;
    }
    draw();
    rsxSetReferenceCommand(rsx, ++screenSent);
    rsxFlushBuffer(rsx);
    return 0;
}
