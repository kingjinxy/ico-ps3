/*
 * The picture, drawn by the RSX (the PS3's graphics chip).
 *
 * As on the PS2, the game draws a picture of 512x448, which is then shrunk to the 512x224 that the TV gets (shrink.fp, exact to the last bit
 * against PCSX2) and shown when the game swaps its buffers. The PS2 sends 224 lines of 240 (240p); here each line is repeated.
 *
 * This file is built with the PS3 library's own headers and 8-byte pointers, not the game's (see the Makefile): pass numbers and addresses only.
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <rsx/rsx.h>
#include <sys/memory.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include "shaders.h"
#include "size.h"

#ifndef COMMANDS
#define COMMANDS 0x80000 /* memory for the RSX's commands, in bytes */
#endif
enum { WIDTH = 512, HEIGHT = 448, SHOWN = 224, IO_SIZE = (COMMANDS + (1 << 20)) & -(1 << 20) };
#define CHECK(x) do { int e = (x); if (e) stop(#x, e); } while (0)

unsigned int screenClear; /* xRGB */

gcmContextData *rsx; /* also for gs.c */
u32 pictureAt, depthAt, depthPitch;
int depthCulls; /* does the RSX throw hidden pixels away before their program runs (Zcull)? For draws where larger depths are nearer, after a clear */
static int culling; /* is it set up? */
u32 shownAt;
static u32 *picture, *shown, wideAt, tvAt[2], shrinkAt;
static int tvWidth, tvHeight, tvNext;
static float (*corners)[4][7][4]; /* two of: 4 corners with place and 6 texture coordinates */

extern void effectsEnd(void); /* effects.h */
extern void debug_assertMessage(const char *file, int line, const char *mes);
static void stop(const char *what, int error)
{
    char s[200];

    snprintf(s, sizeof s, "%s: %08x", what, error);
    debug_assertMessage("screen.c", 0, s);
    sysProcessExit(1);
}

static void onSystem(u64 status, u64 param, void *user)
{
    if (status == SYSUTIL_EXIT_GAME) {
        effectsEnd();
        sysProcessExit(0);
    }
}

static void *local(u32 size, u32 *offset)
{
    void *p = rsxMemalign(128, size); /* 128: some are also read as textures */
    CHECK(!p || rsxAddressToOffset(p, offset));
    return p;
}

/* Zcull needs the depth in tiled memory: lines of certain lengths, 64 KB at a time. Without it all works, only slower. */
static void startDepth(void)
{
    u32 pitch = gcmGetTiledPitchSize(PICTURE_W * 4), high = DEPTH_H + SMALLER * 448, size = (pitch * high + 0xFFFF) & ~0xFFFF;
    char s[60];
    int e;

    depthPitch = pitch;
    CHECK(rsxAddressToOffset(rsxMemalign(0x10000, size), &depthAt));
    e = gcmSetTileInfo(0, GCM_LOCATION_RSX, depthAt, size, pitch, GCM_COMPMODE_DISABLED, 0, 0);
    e = e ? e : gcmBindTile(0);
    e = e ? e : gcmBindZcull(0, depthAt, (PICTURE_W + 63) & ~63, high, 0, GCM_ZCULL_Z24S8, GCM_SURFACE_CENTER_1, GCM_ZCULL_GREATER, GCM_ZCULL_MSB,
                             GCM_SCULL_SFUNC_ALWAYS, 0, 0);
    culling = !e;
    write(1, s, sprintf(s, "depth: lines of %u bytes, Zcull %x\n", pitch, e));
}

static void start(void)
{
    /* the largest the TV takes, but not above 720p */
    static const u16 sizes[] = {VIDEO_RESOLUTION_720, VIDEO_RESOLUTION_480, VIDEO_RESOLUTION_576};
    videoResolution size;
    videoConfiguration config;
    sys_mem_addr_t io;
    void *code;
    u32 bytes;
    char s[40];
    int i;

    /* the system's own memory: the console does not let the RSX use the program's data */
    CHECK(sysMemoryAllocate(IO_SIZE, SYS_MEMORY_PAGE_SIZE_1M, &io));
    CHECK(rsxInit(&rsx, COMMANDS, IO_SIZE, (void *)(u64)io));
    for (i = 0; i < 2 && !videoGetResolutionAvailability(VIDEO_PRIMARY, sizes[i], VIDEO_ASPECT_AUTO, 0); i++) {
    }
    CHECK(videoGetResolution(sizes[i], &size));
    memset(&config, 0, sizeof config);
    config.resolution = sizes[i];
    config.format = VIDEO_BUFFER_FORMAT_XRGB;
    config.pitch = size.width * 4;
    config.aspect = VIDEO_ASPECT_AUTO;
    CHECK(videoConfigure(VIDEO_PRIMARY, &config, NULL, 0));
    tvWidth = size.width;
    tvHeight = size.height;
    for (i = 0; i < 2; i++) {
        memset(local(config.pitch * tvHeight, &tvAt[i]), 0, config.pitch * tvHeight);
        CHECK(gcmSetDisplayBuffer(i, tvAt[i], config.pitch, tvWidth, tvHeight));
    }
    gcmSetFlipMode(GCM_FLIP_VSYNC);
    picture = local(PICTURE_W * PICTURE_H * 4, &pictureAt);
    corners = local(2 * sizeof *corners, &bytes);
    shown = local(PICTURE_W * SHOWN_H * 4, &shownAt);
    local(tvWidth * SHOWN * 4, &wideAt);
    startDepth();
    ((rsxFragmentProgram *)shrink_fp)->fp_control |= 0x40; /* the result is in R0; cgcomp's assembler leaves this out */
    rsxFragmentProgramGetUCode((rsxFragmentProgram *)shrink_fp, &code, &bytes);
    memcpy(local((bytes + 255) & ~255, &shrinkAt), code, bytes);
    write(1, s, sprintf(s, "screen: %dx%d\n", tvWidth, tvHeight));
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, onSystem, NULL);
}

/*
 * Before a group of commands: room for 1024 words, else on to the next part of the command buffer. The library does this too, but wrongly: its
 * functions keep the old write place across the change (seen in their machine code). So it must never come to that.
 */
void screenRoom(void)
{
    if (rsx->end - rsx->current < 1024) {
        const u32 *small = (u32 *)rsx->callback; /* the system's function descriptors have 4-byte addresses */
        u64 descriptor[3] = {small[0], small[1], 0};
        s32 (*volatile next)(gcmContextData *, u32) = (void *)descriptor;

        __asm__ __volatile__("" : : "r"(descriptor) : "memory");
        CHECK(next(rsx, 1024));
    }
}

u32 screenSent; /* the number the RSX writes when it is done with the last list (gs.c) */

/* until then; a stuck RSX ends the program with the place where it stopped */
void screenWait(void)
{
    gcmControlRegister *control = gcmGetControlRegister();
    char s[300];
    int i, tries;

    for (tries = 0; screenSent && control->ref != screenSent; tries++) {
        if (tries == 20000) { /* over 2 seconds */
            u32 begin, get = control->get, *at;
            rsxAddressToOffset(rsx->begin, &begin);
            at = rsx->begin + (int)(get - begin) / 4;
            write(1, s, sprintf(s, "RSX stuck: done %x of %x, get %x put %x, begin %x\n", control->ref, screenSent, get, control->put, begin));
            for (i = -48; i < 16; i += 8) {
                u32 *w = at + i;
                write(1, s, sprintf(s, "%4d: %08x %08x %08x %08x %08x %08x %08x %08x\n", i, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]));
            }
            stop("RSX stuck", 0);
        }
        usleep(100);
    }
}

static void stretch(u32 from, int fromW, int fromPitch, u32 to, int toPitch, int x, int y, int w, int lines)
{
    gcmTransferScale a;
    gcmTransferSurface b;

    memset(&a, 0, sizeof a);
    a.conversion = GCM_TRANSFER_CONVERSION_TRUNCATE;
    a.format = GCM_TRANSFER_SCALE_FORMAT_X8R8G8B8;
    a.operation = GCM_TRANSFER_OPERATION_SRCCOPY;
    a.clipX = a.outX = x;
    a.clipY = a.outY = y;
    a.clipW = a.outW = w;
    a.clipH = a.outH = SHOWN_H * lines;
    a.ratioX = (fromW << 20) / w;
    a.ratioY = (1 << 20) / lines;
    a.inW = fromW;
    a.inH = SHOWN_H;
    a.pitch = fromPitch;
    a.origin = GCM_TRANSFER_ORIGIN_CORNER;
    a.interp = lines == 1 ? GCM_TRANSFER_INTERPOLATOR_LINEAR : GCM_TRANSFER_INTERPOLATOR_NEAREST;
    a.offset = from;
    memset(&b, 0, sizeof b);
    b.format = GCM_TRANSFER_SURFACE_FORMAT_A8R8G8B8;
    b.pitch = toPitch;
    b.offset = to;
    rsxSetTransferScaleMode(rsx, GCM_TRANSFER_LOCAL_TO_LOCAL, GCM_TRANSFER_SURFACE);
    rsxSetTransferScaleSurface(rsx, &a, &b);
}

/* In the middle of the TV: first wider, then each line 2 (480) or 3 times (720p). 720p: 4:3 for the 224 lines, which is what the game's projection
 * reckons with (gsb_SetVSMatrix). 480: as wide as the PS2's own signal, 5 of its 54 MHz clocks a pixel. */
static void show(void)
{
    int w = tvWidth == 1280 ? 896 : 640, lines = tvHeight / 240;

    screenRoom();
    gcmSetWaitFlip(rsx); /* until the buffer is off the TV */
#ifdef BIG
    w = PICTURE_W, lines = 1;
    if (tvHeight != SHOWN_H) {
        stop("this test needs 720p", tvHeight);
    }
    stretch(shownAt, w, w * 4, tvAt[tvNext], tvWidth * 4, (tvWidth - w) / 2, 0, w, lines);
#else
    stretch(shownAt, WIDTH, WIDTH * 4, wideAt, tvWidth * 4, 0, 0, w, 1);
    rsxSetWaitForIdle(rsx);
    stretch(wideAt, w, tvWidth * 4, tvAt[tvNext], tvWidth * 4, (tvWidth - w) / 2, (tvHeight - SHOWN * lines) / 2, w, lines);
#endif
    gcmSetFlip(rsx, tvNext);
    tvNext ^= 1;
}

/* w, lines: of the target, at most the picture's; line: bytes from line to line; full: how many pixels across the screen's place counts */
void screenPart(u32 color, int line, int w, int lines, int full)
{
    gcmSurface s;
    float scale[4] = {full / 2, lines / -2.0f, 1, 0}, middle[4] = {full / 2, lines / 2.0f, 0, 0};

    memset(&s, 0, sizeof s);
    s.type = GCM_SURFACE_TYPE_LINEAR;
    s.colorFormat = GCM_SURFACE_A8R8G8B8;
    s.colorTarget = GCM_SURFACE_TARGET_0;
    s.colorLocation[0] = GCM_LOCATION_RSX;
    s.colorOffset[0] = color;
    s.colorPitch[0] = line;
    s.colorPitch[1] = s.colorPitch[2] = s.colorPitch[3] = 64;
    s.depthFormat = GCM_SURFACE_ZETA_Z24S8;
    s.depthLocation = GCM_LOCATION_RSX;
    s.depthOffset = depthAt;
    s.depthPitch = depthPitch;
    s.width = w;
    s.height = lines;
    rsxSetSurface(rsx, &s);
    rsxSetDepthFormat(rsx, GCM_DEPTH_FORMAT_FLOAT); /* as fine far away as the PS2's 32 bits, nearly */
    rsxSetScissor(rsx, 0, 0, w, lines);
    rsxSetViewport(rsx, 0, 0, full, lines, 0.0f, 1.0f, scale, middle);
    rsxSetColorMask(rsx, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
}

/* wide: how many pixels a line of the target has; the place on the screen always counts from 512 */
void screenTarget(u32 color, int wide, int height)
{
    int w = ACROSS(wide, wide);
    screenPart(color, w * 4, w, height == SHOWN && wide == WIDTH ? SHOWN_H : DOWN(height, wide), ACROSS(WIDTH, wide));
}

/* gsb_Reduction: 512x448 to 512x224 with the stage's tint (128 changes nothing), 2 black pixels all around */
void screenShrink(int red, int green, int blue)
{
    rsxVertexProgram *vp = (rsxVertexProgram *)quad_vp;
    float numbers[4] = {255, 0.5f, 0.25f, 1 / 255.0f}, tint[4] = {red / 128.0f, green / 128.0f, blue / 128.0f, 1 / 512.0f};
    gcmTexture t;
    void *code;
    u32 bytes;
    static int turn;
    int i, j;

    if (!rsx) {
        return;
    }
    screenRoom();
    rsxSetWaitForIdle(rsx);
    screenTarget(shownAt, WIDTH, SHOWN);
    rsxSetClearColor(rsx, 0);
    rsxClearSurface(rsx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
    rsxSetScissor(rsx, 2, 2, PICTURE_W - 4, SHOWN_H - 4);
    rsxSetDepthTestEnable(rsx, GCM_FALSE);
    rsxSetZCullEnable(rsx, GCM_FALSE, GCM_FALSE);
    rsxSetDepthWriteEnable(rsx, GCM_FALSE);
    rsxSetBlendEnable(rsx, GCM_FALSE);
    rsxSetAlphaTestEnable(rsx, GCM_FALSE);
    rsxSetCullFaceEnable(rsx, GCM_FALSE);

    memset(&t, 0, sizeof t);
    t.format = 0x80 | GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN; /* 0x80: PSL1GHT leaves it out */
    t.mipmap = 1;
    t.dimension = GCM_TEXTURE_DIMS_2D;
    t.remap = 0xaae4; /* each colour from itself */
    t.width = PICTURE_W;
    t.height = PICTURE_H;
    t.depth = 1;
    t.location = GCM_LOCATION_RSX;
    t.pitch = PICTURE_W * 4;
    t.offset = pictureAt;
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    rsxLoadTexture(rsx, 0, &t);
    rsxTextureControl(rsx, 0, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
    rsxTextureFilter(rsx, 0, 0, GCM_TEXTURE_NEAREST, GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
    rsxTextureWrapMode(rsx, 0, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);

    rsxVertexProgramGetUCode(vp, &code, &bytes);
    rsxLoadVertexProgram(rsx, vp, code);
    rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)shrink_fp, shrinkAt, GCM_LOCATION_RSX);

    turn ^= 1; /* the RSX may still read the last one */
    for (i = 0; i < 4; i++) {
        int x = i == 1 || i == 2, y = i >= 2;
        float at[4] = {2 * x - 1, 1 - 2 * y, 0, 1};

        for (j = 0; j < 4; j++) { /* the pixel, its right neighbour, and both a line below */
            float uv[4] = {x + (j & 1) / (float)PICTURE_W, y + ((j >> 1) - 0.5f) / PICTURE_H, 0, 1};
            memcpy(corners[turn][i][1 + j], uv, sizeof uv);
        }
        memcpy(corners[turn][i][0], at, sizeof at);
        memcpy(corners[turn][i][5], numbers, sizeof numbers);
        memcpy(corners[turn][i][6], tint, sizeof tint);
    }
    for (j = 0; j < 7; j++) {
        rsxAddressToOffset(corners[turn][0][j], &bytes);
        rsxBindVertexArrayAttrib(rsx, j ? GCM_VERTEX_ATTRIB_TEX0 + j - 1 : GCM_VERTEX_ATTRIB_POS, 0, bytes, sizeof corners[0][0], 4,
                                 GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    }
    rsxInvalidateVertexCache(rsx);
    rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, 0, 4);
    rsxSetWaitForIdle(rsx);
    rsxFlushBuffer(rsx);
}

static void begin(void)
{
    screenRoom();
    screenTarget(pictureAt, WIDTH, HEIGHT);
    rsxSetDepthWriteEnable(rsx, GCM_TRUE);
    rsxSetClearColor(rsx, screenClear);
    rsxSetClearDepthStencil(rsx, 0);
    rsxClearSurface(rsx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A | GCM_CLEAR_Z | GCM_CLEAR_S);
    if ((depthCulls = culling)) {
        rsxSetZCullControl(rsx, GCM_ZCULL_GREATER, GCM_ZCULL_MSB);
    }
}

/* the same picture once more, for tests/console.c */
void screenAgain(void)
{
    begin();
}

/* the game's swap, once a frame */
int sceGsSwapDBuff(void *db, int id)
{
    sysUtilCheckCallback();
    if (rsx) {
        show();
    } else {
        start();
    }
    begin();
    rsxFlushBuffer(rsx);
    return 0;
}

/* for tests: the picture as drawn (512x448) or shown (512x224) as it is now, xRGB */
void *screenPicture(int asShown, unsigned int *bytes)
{
    *bytes = PICTURE_W * (asShown ? SHOWN_H : PICTURE_H) * 4;
    if (rsx) {
        rsxFinish(rsx, ++screenSent);
    }
    return asShown ? shown : picture;
}
