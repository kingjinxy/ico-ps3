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
#include <unistd.h>
#include <rsx/rsx.h>
#include "shaders.h"

enum { WIDTH = 512, HEIGHT = 448, VERTICES = 1 << 17, TEXTURES = 1024, MODELS = 1 << 13, MODEL_BYTES = 32 << 20 };
enum { /* registers; those for the second context follow at + 1 */
    PRIM, RGBAQ, ST, UV, XYZF2, XYZ2, TEX0, CLAMP = 8, XYZF3 = 0xC, XYZ3, TEX1 = 0x14, XYOFFSET = 0x18, MIPTBP = 0x34, TEXA = 0x3B, SCISSOR = 0x40, ALPHA = 0x42,
    TEST = 0x47, PABE = 0x49, FBA = 0x4A, FRAME = 0x4C, ZBUF = 0x4E, BITBLTBUF = 0x50, TRXPOS, TRXREG, TRXDIR
};
/* The PS2 keeps 32 bits of depth. Half of the RSX's range is left over: models reach twice the PS2's greatest number just before the eye. */
#define DEEPEST 8589934592.0f
#define HALVES(x) ((x) >> 32 | (x) << 32) /* the game stores 8-byte numbers with the low half first */
#define BITS(x, at, n) ((u32)((x) >> (at)) & ((1u << (n)) - 1))
#define NOT_YET(what) do { static int said; if (!said++) write(1, "GS, not yet: " what "\n", sizeof "GS, not yet: " what); } while (0)

typedef struct { float x, y, z, u, v, q; u8 color[4]; u32 none; } __attribute__((aligned(8))) Vertex; /* 32 bytes, see add() */
typedef struct { u32 image, w, h, psm; } Upload;
typedef struct { float x, y, z, u, v; u8 color[4]; float normal[4]; } __attribute__((aligned(8))) ModelVertex; /* 40 bytes */
typedef struct { u32 data, vertices, indices, room; int count, prim, perVertex; } Model; /* count -1: to be made anew */
typedef struct { u32 image, palette, sum, look, texa; void *pixels; gcmTexture t; } Texture;

extern gcmContextData *rsx; /* screen.c */
extern void screenRoom(void);
extern void screenWait(void);
extern void screenTarget(u32 color, int height);
extern u32 screenSent, pictureAt, depthAt;

static u64 regs[256];
static Upload uploads[1 << 14]; /* by place in the GS's memory */
static Texture textures[TEXTURES];
static int textureCount;
static Vertex *vertices, corner[3];
static u32 verticesAt, programAt[3];
static unsigned char *const programs[3] = {gs_fp, mesh_fp, fog_fp};
static u32 depthCopy; /* where the GS's memory has a copy of the depth */
static int used, drawn, corners;
static Model models[MODELS]; /* by address of the vertices */
static u8 *modelBytes;
static u32 modelBytesAt, modelUsed;
static int modelCount, modelProgram, numbersNew; /* is mesh.vp the RSX's vertex program now? does it need numbers[]? */
static float numbers[27][4] = {[20] = {0.5f - 2048, 0.5f - 2048}, [21] = {2.0f / WIDTH, -2.0f / HEIGHT, 16 / DEEPEST, 1 / 255.0f},
                               [25] = {16, 1 / 16.0f, 255, 0.5f}, [26] = {0.125f, 0.25f, 2, 0}}; /* for mesh.vp */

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
    u32 across = 0, down = 0, bit, atX, atY; /* which bits of a pixel's place in the RSX's order are x's and y's: in turns, then the longer side's */

    for (i = 0; palette && i < n; i++) {
        int at = n == 16 ? i + BITS(tex0, 56, 5) * 16 : (i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1;
        colors[i] = BITS(tex0, 51, 4) ? color16((u8 *)(u64)palette + 2 * at, regs[TEXA]) : argb(((u32 *)(u64)palette)[at]);
    }
    for (i = bit = 1; i < w || i < h; i <<= 1) {
        if (i < w) {
            across |= bit, bit <<= 1;
        }
        if (i < h) {
            down |= bit, bit <<= 1;
        }
    }
    for (y = atY = 0; y < h && y < up->h; y++, atY = (atY - down) & down) {
        for (x = atX = 0; x < w && x < up->w; x++, atX = (atX - across) & across) {
            i = y * up->w + x;
            out[atY | atX] = psm == 0x14 ? colors[in[i >> 1] >> (i & 1) * 4 & 15] : psm == 0x13 ? colors[in[i]] : psm == 0 ? argb(((u32 *)in)[i])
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
        if (textures[i].image == image + 32) { /* the pixels come after two quadwords of commands */
            textures[i].image = 0; /* its memory is used again by the next of the same size */
        }
    }
}

static void mode(int model);
static gcmTexture *fog(u64 tex0);
static gcmTexture plainTexture(int w, int h, u32 at);

static gcmTexture *texture(u64 tex0)
{
    Upload *up = &uploads[BITS(tex0, 0, 14)];
    int w = 1 << BITS(tex0, 26, 4), h = 1 << BITS(tex0, 30, 4), psm = BITS(tex0, 20, 6), i, old = -1, levels = 1, size = w * h;
    Upload *smaller[4] = {up};
    u32 palette = psm == 0x13 || psm == 0x14 ? uploads[BITS(tex0, 37, 14)].image : 0, sum = 0, look = BITS(tex0, 20, 14) | BITS(tex0, 51, 10) << 14;
    Texture *t;

    if (psm == 0x1B && depthCopy && BITS(tex0, 0, 14) == depthCopy) {
        return fog(tex0);
    }
    if (!up->image || up->psm != psm || (psm > 2 && !palette)) {
        NOT_YET("a texture that was drawn, or stored in another way");
        return NULL;
    }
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
            return &t->t;
        }
        if (!t->image && t->t.width == w && t->t.height == h && t->t.mipmap == levels) {
            old = i;
        }
    }
    if (old < 0 && textureCount == TEXTURES) {
        NOT_YET("more than 1024 textures");
        return NULL;
    }
    t = &textures[old < 0 ? textureCount : old];
    if (old < 0) {
        t->pixels = rsxMemalign(128, size * 4);
        if (!t->pixels) {
            NOT_YET("RSX memory full");
            return NULL;
        }
        textureCount++;
        rsxAddressToOffset(t->pixels, (u32 *)&i);
        t->t = plainTexture(w, h, i);
        t->t.format = 0x80 | GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_SWZ;
        t->t.pitch = 0;
        t->t.mipmap = levels;
    }
    t->image = up->image, t->palette = palette, t->sum = sum, t->look = look, t->texa = regs[TEXA] ^ regs[TEXA] >> 32;
    memset(t->pixels, 0, size * 4);
    for (i = size = 0; i < levels; i++) {
        int wide = w >> i ? w >> i : 1, high = h >> i ? h >> i : 1;
        convert((u32 *)t->pixels + size, wide, high, smaller[i], tex0, palette);
        size += wide * high;
    }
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

static void mode(int model)
{
    rsxVertexProgram *vp = model ? (rsxVertexProgram *)mesh_vp : (rsxVertexProgram *)quad_vp;
    void *code;
    u32 bytes;

    rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)programs[model], programAt[model], GCM_LOCATION_RSX);
    modelProgram = model;
    rsxVertexProgramGetUCode(vp, &code, &bytes);
    rsxLoadVertexProgram(rsx, vp, code);
    if (model) {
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

/* ZFog.c reads the depth as a picture with palette; made here as a picture of its own */
static gcmTexture *fog(u64 tex0)
{
    static gcmTexture result, palette, depth;
    static u32 *colors;
    static Vertex *v;
    static u32 vAt;
    float c[2][4] = {{255, 0.5f, 1 / 65536.0f, 1 / 256.0f}, {-110, 1 + 1 / 262144.0f, 0.5f / 256, 0}};
    Upload *up = &uploads[BITS(tex0, 37, 14)];
    int i, j;

    if (!up->image) {
        return NULL;
    }
    if (!v) {
        u32 at;
        rsxAddressToOffset(rsxMemalign(128, WIDTH * 512 * 4), &at);
        result = plainTexture(WIDTH, 512, at);
        colors = rsxMemalign(128, 1024);
        rsxAddressToOffset(colors, &at);
        palette = plainTexture(256, 1, at);
        depth = plainTexture(WIDTH, HEIGHT, depthAt);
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
    for (i = 0; i < 256; i++) {
        u32 c = ((u32 *)(u64)up->image)[(i & ~0x18) | (i & 8) << 1 | (i & 16) >> 1]; /* a number made by the game, not bytes from the disc */
        colors[i] = (c & 0xFF00FF00) | (c & 0xFF) << 16 | (c >> 16 & 0xFF);
    }
    screenRoom();
    rsxSetWaitForIdle(rsx);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    screenTarget(result.offset, HEIGHT);
    mode(0);
    rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)fog_fp, programAt[2], GCM_LOCATION_RSX);
    setTexture(0, &depth);
    setTexture(1, &palette);
    rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX2, c[0]);
    rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX3, c[1]);
    rsxSetDepthTestEnable(rsx, GCM_FALSE);
    rsxSetDepthWriteEnable(rsx, GCM_FALSE);
    rsxSetBlendEnable(rsx, GCM_FALSE);
    rsxSetAlphaTestEnable(rsx, GCM_FALSE);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, vAt, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0, 0, vAt + 12, sizeof(Vertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, 0, 4);
    rsxSetWaitForIdle(rsx);
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    screenRoom();
    screenTarget(pictureAt, HEIGHT);
    mode(0);
    rsxTextureControl(rsx, 1, GCM_FALSE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
    return &result;
}

/* what waits in vertices[], or a model */
static void draw(const Model *model)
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
    if (first == used && !model) {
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
        u32 at;
        one.pixels = rsxMemalign(128, n);
        memset(one.pixels, 128, n);
        rsxAddressToOffset(one.pixels, &at);
        one.t = plainTexture(1, 1, at);
        one.t.pitch = n;
        t = plain = &one.t;
    }
    screenRoom();
    if (modelProgram != !!model) {
        mode(!!model);
    }
    if (model) {
        u64 offset = reg(XYOFFSET);
        numbers[20][0] = 0.5f - WIDTH / 2 - BITS(offset, 0, 16) / 16.0f;
        numbers[20][1] = 0.5f - HEIGHT / 2 - BITS(offset, 32, 16) / 16.0f;
        numbers[22][2] = t->width;
        numbers[22][3] = t->height;
        if (textured && BITS(tex0, 35, 2)) {
            NOT_YET("a model with another texture function (TFX)");
        }
        rsxLoadVertexProgramParameterBlock(rsx, numbersNew ? 0 : 20, numbersNew ? 27 : 5, numbers[numbersNew ? 0 : 20]);
        numbersNew = 0;
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_POS, 0, model->vertices, sizeof(ModelVertex), 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX0, 0, model->vertices + 12, sizeof(ModelVertex), 2, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_TEX1, 0, model->vertices + 20, sizeof(ModelVertex), 4, GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_RSX);
        rsxBindVertexArrayAttrib(rsx, GCM_VERTEX_ATTRIB_NORMAL, 0, model->vertices + 24, sizeof(ModelVertex), 4, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    }
    if (model) {
        c[0][2] = (float)((int)(reg(TEX1) >> 32 << 20) >> 20) / 16; /* K */
    }
    blend(c[4]);
    for (i = 0; i < 5; i++) {
        rsxDrawVertex4f(rsx, GCM_VERTEX_ATTRIB_TEX2 + i, c[i]);
    }
    setTexture(0, t);
    if (model && textured) {
        static const u8 filters[6] = {GCM_TEXTURE_NEAREST, GCM_TEXTURE_LINEAR, GCM_TEXTURE_NEAREST_MIPMAP_NEAREST, GCM_TEXTURE_NEAREST_MIPMAP_LINEAR,
                                      GCM_TEXTURE_LINEAR_MIPMAP_NEAREST, GCM_TEXTURE_LINEAR_MIPMAP_LINEAR};
        u64 tex1 = reg(TEX1);
        if (BITS(tex1, 0, 1) || BITS(tex1, 19, 2) || (clamp & 10)) {
            NOT_YET("a model with its texture's size or edge chosen in another way");
        }
        rsxTextureControl(rsx, 0, GCM_TRUE, 0, (t->mipmap - 1) << 8, GCM_TEXTURE_MAX_ANISO_1);
        rsxTextureFilter(rsx, 0, 0, filters[BITS(tex1, 6, 3) % 6], BITS(tex1, 5, 1) ? GCM_TEXTURE_LINEAR : GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
        rsxTextureWrapMode(rsx, 0, clamp & 1 ? GCM_TEXTURE_CLAMP_TO_EDGE : GCM_TEXTURE_REPEAT, clamp & 4 ? GCM_TEXTURE_CLAMP_TO_EDGE : GCM_TEXTURE_REPEAT,
                           GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
    }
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
        if (model) {
            rsxDrawIndexArray(rsx, GCM_TYPE_TRIANGLES, model->indices, model->count, GCM_INDEX_TYPE_16B, GCM_LOCATION_RSX);
        } else {
            rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, first, used - first);
        }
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

static struct { int program, routine; u32 unpack; const float *data; } vector; /* what the vector unit would run, and what was last sent to it */

/* the vertices at this address are new ones (Packet.c, RegistPacket.c) */
void gsForgetModel(u32 data)
{
    int i;
    for (i = data / 16 % MODELS; models[i].data; i = (i + 1) % MODELS) {
        if (models[i].data == data) {
            models[i].count = -1;
        }
    }
}

/* Packet.c's vertices: parts of up to 192 quadwords, each with a tag for the GS and strips of place, (normal), texture place, colour */
static void copy(Model *m, const u32 *from, int quads)
{
    const u32 *p, *end = from + 4 * quads;
    ModelVertex *to;
    u16 *index;
    u32 bytes;
    int n = 0, vertices = 0, i, j;

    for (p = from; p < end && (p[3] >> 24 & 0x7F) == 0x6C; p += 4 * BITS(p[3], 16, 8) + 4) {
        n = p[4] & 0x7FFF;
        vertices += n;
        m->perVertex = n ? (BITS(p[3], 16, 8) - 1) / n : 0;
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
    bytes = (vertices * sizeof *to + 3 * vertices * sizeof *index + 127) & ~127;
    if (bytes > m->room) {
        if (modelUsed + bytes > MODEL_BYTES) {
            NOT_YET("memory for models full");
            return;
        }
        m->vertices = modelUsed, m->room = bytes;
        modelUsed += bytes;
    }
    to = (ModelVertex *)(modelBytes + m->vertices);
    index = (u16 *)(to + vertices);
    m->indices = m->vertices + vertices * sizeof *to;
    for (i = 0, p = from; p < end && (p[3] >> 24 & 0x7F) == 0x6C; p += 4 * BITS(p[3], 16, 8) + 4) {
        const float *v = (float *)p + 8;
        int strip = 0;

        for (n = p[4] & 0x7FFF; n; n--, i++, v += 4 * m->perVertex) {
            const float *st = v + 4 * m->perVertex - 8, *color = st + 4;
            union { ModelVertex v; u64 parts[5]; } new = {{v[0], v[1], v[2], st[0], st[1], {color[0], color[1], color[2], color[3]}, {0, 0, 0, 0}}};

            if (m->perVertex > 3) {
                memcpy(new.v.normal, v + 4, 16);
            }
            for (j = 0; j < 5; j++) {
                ((volatile u64 *)&to[i])[j] = new.parts[j];
            }
            strip = st[3] < 1 ? 1 : strip + 1; /* 0 marks the first of a strip */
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
    Model *m, moved;

    if (vector.program != 1 && vector.program != 2) {
        NOT_YET("animated characters");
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
        m->data = at, m->count = -1;
    }
    if (m->count < 0) {
        copy(m, data, quads);
        rsxInvalidateVertexCache(rsx);
    }
    if (!m->count) {
        return;
    }
    if (m->perVertex != vector.program + 2) {
        NOT_YET("a model whose vertices do not fit the program");
        return;
    }
    numbers[23][0] = vector.program == 2 && (way == 32 || way == 36);
    numbers[23][1] = vector.program == 2 && way == 34;
    numbers[23][2] = vector.program == 1 || way == 38;
    numbers[24][0] = way != 38;
    numbers[24][1] = way == 38;
    numbers[24][2] = 1;
    set(PRIM, m->prim);
    draw(NULL);
    moved = *m;
    moved.vertices += modelBytesAt, moved.indices += modelBytesAt;
    draw(&moved);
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

static void vif(const u32 *p, u32 words);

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
    } else if (n == 2 && data) {
        numbers[22][0] = data[0], numbers[22][1] = data[1];
    } else if (n == 16 && data && (vector.program == 1 || vector.program == 2)) {
        memcpy(numbers[0], data, 64);
        memcpy(numbers[12], data + 32, 64);
        numbersNew = 1;
    } else if (n == 18 && data && vector.program == 2) {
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
            } else {
                gif.left--;
                quadword(p);
                p += 4;
            }
        } else if (gif.skip) {
            u32 n = end - p < gif.skip ? end - p : gif.skip;
            if (vector.unpack >> 24 == 0x6C && n == gif.skip && !((u32)(u64)p & 15)) { /* its data, whole and in one place */
                if (BITS(vector.unpack, 15, 1)) {
                    vector.data = (float *)p;
                } else if (BITS(vector.unpack, 0, 24) == 0x100000) { /* gsb_MakeCommonMatrix */
                    memcpy(numbers[22], (float *)p + 8, 8);
                    memcpy(numbers[16], (float *)p + 48, 64);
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

    vertices = rsxMemalign(128, VERTICES * sizeof *vertices);
    rsxAddressToOffset(vertices, &verticesAt);
    modelBytes = rsxMemalign(128, MODEL_BYTES);
    rsxAddressToOffset(modelBytes, &modelBytesAt);
    for (i = 0; i < 3; i++) {
        rsxFragmentProgram *fp = (rsxFragmentProgram *)programs[i];
        void *code, *to = rsxMemalign(64, 4096);
        u32 bytes;
        fp->fp_control |= 0x40; /* the result is in R0; cgcomp's assembler leaves this out */
        rsxFragmentProgramGetUCode(fp, &code, &bytes);
        rsxAddressToOffset(to, &programAt[i]);
        memcpy(to, code, bytes);
    }
}

/* dl_Swap: the whole frame */
int sceDmaSend(void *channel, void *list)
{
    u32 at = (u32)(u64)list, back[2], bytes;
    int depth = 0, more = 1;

    if (!rsx || at < 16) { /* the vector unit's programs, for the port only numbers (DisplayP2O.c) */
        return 0;
    }
    if (!vertices) {
        start();
    }
    screenWait(); /* the last list still uses the vertices */
    used = drawn = 0;
    depthCopy = 0;
    memset(&gif, 0, sizeof gif);
    vector.data = NULL;
    numbersNew = 1;
    /* what the PS2's buffer swap sets */
    regs[FRAME] = 0x40 | 8 << 16;
    regs[ZBUF] = 0x300000C0;
    regs[XYOFFSET] = (2048 - WIDTH / 2) << 4 | (u64)(2048 - HEIGHT / 2) << 36;
    regs[SCISSOR] = (WIDTH - 1) << 16 | (u64)(HEIGHT - 1) << 48;
    regs[TEST] = 0x50000;

    screenRoom();
    rsxSetCullFaceEnable(rsx, GCM_FALSE);
    mode(0);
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
    rsxSetReferenceCommand(rsx, ++screenSent);
    rsxFlushBuffer(rsx);
    return 0;
}
