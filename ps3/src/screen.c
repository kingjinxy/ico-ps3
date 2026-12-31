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
#include <sys/sem.h>
#include <sys/thread.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include "shaders.h"
#include "size.h"

#ifndef COMMANDS
#define COMMANDS 0x80000 /* memory for the RSX's commands, in bytes */
#endif
enum { WIDTH = 512, HEIGHT = 448, SHOWN = 224, IO_SIZE = (COMMANDS + (1 << 20)) & -(1 << 20) };
#define CHECK(x) do { int e = (x); if (e) stop(#x, e); } while (0)

static unsigned int background; /* ARGB; each room has its own (gsb_SetBGColor) */

gcmContextData *rsx; /* also for gs.c */
u32 pictureAt, depthAt, depthPitch;
static u32 smallDepthAt; /* for targets narrower than the picture: the water's mirror has its own on the PS2 (ZBUF 0x160) */
int depthCulls; /* does the RSX throw hidden pixels away before their program runs (Zcull)? For draws where larger depths are nearer, after a clear */
static int culling; /* is it set up? */
u32 shownAt;
static u32 *picture, *shown, *tv[2], wideAt, tvAt[2], shrinkAt, movieAt, cubicAt;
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
    local(WIDTH * HEIGHT * 4, &smallDepthAt);
    e = gcmSetTileInfo(0, GCM_LOCATION_RSX, depthAt, size, pitch, GCM_COMPMODE_DISABLED, 0, 0);
    e = e ? e : gcmBindTile(0);
    e = e ? e : gcmBindZcull(0, depthAt, (PICTURE_W + 63) & ~63, high, 0, GCM_ZCULL_Z24S8, GCM_SURFACE_CENTER_1, GCM_ZCULL_GREATER, GCM_ZCULL_MSB,
                             GCM_SCULL_SFUNC_ALWAYS, 0, 0);
    culling = !e;
    write(1, s, sprintf(s, "depth: lines of %u bytes, Zcull %x\n", pitch, e));
}

static u32 program(unsigned char *fp)
{
    void *code;
    u32 bytes, at;

    ((rsxFragmentProgram *)fp)->fp_control |= 0x40; /* the result is in R0; cgcomp's assembler leaves this out */
    rsxFragmentProgramGetUCode((rsxFragmentProgram *)fp, &code, &bytes);
    memcpy(local((bytes + 255) & ~255, &at), code, bytes);
    return at;
}

static void start(void)
{
    /* the largest the TV takes, but not above 720p */
    static const u16 sizes[] = {VIDEO_RESOLUTION_720, VIDEO_RESOLUTION_480, VIDEO_RESOLUTION_576};
    videoResolution size;
    videoConfiguration config;
    sys_mem_addr_t io;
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
        memset(tv[i] = local(config.pitch * tvHeight, &tvAt[i]), 0, config.pitch * tvHeight);
        CHECK(gcmSetDisplayBuffer(i, tvAt[i], config.pitch, tvWidth, tvHeight));
    }
    gcmSetFlipMode(GCM_FLIP_VSYNC);
    picture = local(PICTURE_W * PICTURE_H * 4, &pictureAt);
    corners = local(2 * sizeof *corners, &bytes);
    shown = local(PICTURE_W * SHOWN_H * 4, &shownAt);
    local(tvWidth * SHOWN * 4, &wideAt);
    startDepth();
    shrinkAt = program(SMALLER ? tint_fp : shrink_fp);
    movieAt = program(movie_fp);
    cubicAt = program(cubic_fp);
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

/*
 * The game's lists are turned into commands for the RSX (gs.c) on a thread of their own while the game makes the next frame, as the PS2's DMA sends
 * them. The game is made for that: it waits with sceGsSyncPath, has two of all that changes, and frees memory two frames later (delayFreeManager.c).
 * Whoever else gives the RSX commands or looks at its pictures waits here first.
 */
extern void gsList(u32 list);
extern int kernelTimed, systemStatus[];
static volatile int listBusy;
#ifdef LATE /* a test: each list only when somebody waits for it, so that whatever changes too early shows, the same in each run */
static int listHeld;
#endif
static u32 listAt;
static sys_sem_t listStart;

static void lists(void *arg)
{
    __asm__ __volatile__("mtfsfi 7,1"); /* round toward zero, see main() in kernel.c */
    for (;;) {
        CHECK(sysSemWait(listStart, 0));
        gsList(listAt);
        __sync_synchronize();
        listBusy = 0;
    }
}

static void listWait(void)
{
#ifdef LATE
    if (listHeld) {
        listHeld = 0;
        CHECK(sysSemPost(listStart, 1));
    }
#endif
    while (listBusy) {
        usleep(50);
    }
    __sync_synchronize();
}

/* mode 1: is the list still on its way? The game then tries again at the next screen, but resets the GS after eleven times; a list with a new room's
 * textures can take longer here than on the PS2, so before that this waits. It always does in runs that must repeat exactly. */
int sceGsSyncPath(int mode, int timeout)
{
    static int asked;

    if (mode && listBusy && kernelTimed == 1 && ++asked < 10) {
        return 1;
    }
    asked = 0;
    listWait();
    return 0;
}

/* dl_Swap */
int sceDmaSend(void *channel, void *list)
{
    if (!rsx || (u32)(u64)list < 16) { /* the vector unit's programs, for the port only numbers (DisplayP2O.c) */
        return 0;
    }
    listWait();
    if (!listStart) {
        sys_sem_attr_t attr = {SYS_SEM_ATTR_PROTOCOL, SYS_SEM_ATTR_PSHARED, 0, 0, 0, "lists"};
        sys_ppu_thread_t id;
        s32 priority;

        CHECK(sysSemCreate(&listStart, &attr, 0, 1));
        CHECK(sysThreadGetId(&id));
        CHECK(sysThreadGetPriority(id, &priority));
        CHECK(sysThreadCreate(&id, lists, 0, priority, 0x20000, 0, "lists"));
    }
    listAt = (u32)(u64)list;
    listBusy = 1;
    __sync_synchronize(); /* all that was written before */
#ifdef LATE
    listHeld = 1;
#else
    CHECK(sysSemPost(listStart, 1));
#endif
    /* While a room is changed: the first list is still of the last room, whose memory is free already. The PS2's disc was too slow to bring anything new
     * in time, the PS3's is not. */
    if (systemStatus[6]) {
        listWait();
    }
    return 0;
}

/* where the game's picture goes on the TV, see show() */
static int shownW(void) { return tvWidth == 1280 ? 896 : 640; }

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

static int movieLeft; /* how many of the TV's two pictures still have a movie around the place of the game's */

/* In the middle of the TV: first wider, then each line 2 (480) or 3 times (720p). 720p: 4:3 for the 224 lines, which is what the game's projection
 * reckons with (gsb_SetVSMatrix). 480: as wide as the PS2's own signal, 5 of its 54 MHz clocks a pixel. */
static void show(void)
{
    int w = shownW(), lines = tvHeight / 240;

    screenRoom();
    gcmSetWaitFlip(rsx); /* until the buffer is off the TV */
    if (movieLeft) {
        movieLeft--;
        rsxSetWaitForIdle(rsx);
        screenPart(tvAt[tvNext], tvWidth * 4, tvWidth, tvHeight, tvWidth);
        rsxSetClearColor(rsx, 0);
        rsxClearSurface(rsx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
        rsxSetWaitForIdle(rsx);
    }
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
    /* too wide for the depth: the TV's, where depth is off; but the RSX still wants to know a place that fits */
    s.depthOffset = line > depthPitch ? color : w < WIDTH ? smallDepthAt : depthAt;
    s.depthPitch = line > depthPitch || w < WIDTH ? line : depthPitch;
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

/* to copy or mix a whole picture: nothing but the pixel program */
static void plain(void)
{
    rsxSetDepthTestEnable(rsx, GCM_FALSE);
    rsxSetZCullEnable(rsx, GCM_FALSE, GCM_FALSE);
    rsxSetDepthWriteEnable(rsx, GCM_FALSE);
    rsxSetBlendEnable(rsx, GCM_FALSE);
    rsxSetAlphaTestEnable(rsx, GCM_FALSE);
    rsxSetCullFaceEnable(rsx, GCM_FALSE);
}

static void quad(float (*c)[7][4], unsigned char *fp, u32 fpAt)
{
    rsxVertexProgram *vp = (rsxVertexProgram *)quad_vp;
    void *code;
    u32 at;
    int j;

    rsxVertexProgramGetUCode(vp, &code, &at);
    rsxLoadVertexProgram(rsx, vp, code);
    rsxLoadFragmentProgramLocation(rsx, (rsxFragmentProgram *)fp, fpAt, GCM_LOCATION_RSX);
    for (j = 0; j < 7; j++) {
        rsxAddressToOffset(c[0][j], &at);
        rsxBindVertexArrayAttrib(rsx, j ? GCM_VERTEX_ATTRIB_TEX0 + j - 1 : GCM_VERTEX_ATTRIB_POS, 0, at, sizeof c[0], 4,
                                 GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    }
    rsxInvalidateVertexCache(rsx);
    rsxDrawVertexArray(rsx, GCM_TYPE_QUADS, 0, 4);
}

/* gsb_Reduction: 512x448 to 512x224 with the stage's tint (128 changes nothing), 2 black pixels all around */
void screenShrink(int red, int green, int blue)
{
    float numbers[4] = {255, 0.5f, 0.25f, 1 / 255.0f}, tint[4] = {red / 128.0f, green / 128.0f, blue / 128.0f, 1 / 512.0f};
    gcmTexture t;
    extern float owed; /* gs.c */
    static int turn;
    int i, j;

    if (!rsx) {
        return;
    }
    listWait();
    if (SMALLER) {
        tint[3] = (0.499f + owed) / 255, owed = 0;
    }
    screenRoom();
    rsxSetWaitForIdle(rsx);
    screenTarget(shownAt, WIDTH, SHOWN);
    rsxSetClearColor(rsx, 0);
    rsxClearSurface(rsx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
    rsxSetScissor(rsx, 2, 2, PICTURE_W - 4, SHOWN_H - 4);
    plain();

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

    turn ^= 1; /* the RSX may still read the last one */
    for (i = 0; i < 4; i++) {
        int x = i == 1 || i == 2, y = i >= 2;
        float at[4] = {2 * x - 1, 1 - 2 * y, 0, 1};

        for (j = 0; j < 4; j++) { /* the pixel, its right neighbour, and both a line below */
            float uv[4] = {x + (j & 1) / (float)PICTURE_W, y + (SMALLER ? 0 : (j >> 1) - 0.5f) / PICTURE_H, 0, 1};
            memcpy(corners[turn][i][1 + j], uv, sizeof uv);
        }
        memcpy(corners[turn][i][0], at, sizeof at);
        memcpy(corners[turn][i][5], numbers, sizeof numbers);
        memcpy(corners[turn][i][6], tint, sizeof tint);
    }
    quad(corners[turn], SMALLER ? tint_fp : shrink_fp, shrinkAt);
    rsxSetWaitForIdle(rsx);
    rsxFlushBuffer(rsx);
}

/*
 * Movies: 720x480, of which 640x448 is film. Each picture is two of the TV's, 1/60 s apart: the even lines, then the odd ones; movie.fp makes each whole,
 * for which it also needs the pictures before and after. 480: shown like that. 720p and up: as high as the TV and 4:3, by cubic.fp.
 */
enum { FILM_W = 720, FILM_H = 480, FILM_X = 40, FILM_Y = 13, WHOLE_W = 640, WHOLE_H = 448, LINE = 768 }; /* LINE: bytes; colours have half */
enum { FILMS = 5 }; /* before, now, after, and what half pictures waiting for the RSX still read */
static u64 *film[FILMS];
static u32 filmAt[FILMS], wholeAt;
static int filmNow, filmLast; /* pictures shown and copied, counted from 1 */

static int movieH(void) { return tvHeight >= 720 ? tvHeight : WHOLE_H; }
static int movieW(void) { return tvHeight >= 720 ? tvHeight * 4 / 3 : WHOLE_W; }

/* one colour, in the PS2's order, until the first picture; also in place of the game's last picture */
void movieClear(u32 color)
{
    int w = movieW(), high = movieH();

    listWait();
    filmNow = filmLast = 0;
    movieLeft = 2;
    screenRoom();
    gcmSetWaitFlip(rsx);
    rsxSetWaitForIdle(rsx);
    rsxSetClearColor(rsx, (color & 255) << 16 | (color & 0xFF00) | (color >> 16 & 255));
    screenPart(shownAt, PICTURE_W * 4, PICTURE_W, SHOWN_H, PICTURE_W);
    rsxClearSurface(rsx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
    screenPart(tvAt[tvNext], tvWidth * 4, tvWidth, tvHeight, tvWidth);
    rsxSetScissor(rsx, (tvWidth - w) / 2, (tvHeight - high) / 2, w, high);
    rsxClearSurface(rsx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
    gcmSetFlip(rsx, tvNext);
    tvNext ^= 1;
    rsxFlushBuffer(rsx);
}

/* Y, U and V one after the other */
static void copyFilm(u32 address)
{
    const u64 *from = (const u64 *)(u64)address;
    u64 *to;
    int i, j, n;

    if (!film[0]) {
        for (i = 0; i < FILMS; i++) {
            film[i] = local(LINE * FILM_H * 3 / 2, &filmAt[i]);
        }
        local(WHOLE_W * WHOLE_H * 4, &wholeAt);
    }
    to = film[++filmLast % FILMS];
    for (i = 0; i < FILM_H * 2; i++) {
        n = i < FILM_H ? 1 : 2;
        for (j = 0; j < FILM_W / 8 / n; j++) { /* not memcpy: the RSX's memory only takes aligned writes */
            to[j] = from[j];
        }
        from += FILM_W / 8 / n;
        to += LINE / 8 / n;
    }
}

/* the next picture, and the one after it if it is there already, else 0 */
void moviePicture(u32 address, u32 after)
{
    if (filmLast == filmNow) {
        copyFilm(address);
    }
    if (++filmNow == filmLast && after) {
        copyFilm(after);
    }
}

static void filmTexture(int unit, int number, int part) /* part: 0 all of Y; 1, 2 and 3, 4: U and V of the even and odd lines */
{
    gcmTexture t;

    memset(&t, 0, sizeof t);
    t.format = 0x80 | GCM_TEXTURE_FORMAT_B8 | GCM_TEXTURE_FORMAT_LIN;
    t.mipmap = 1;
    t.dimension = GCM_TEXTURE_DIMS_2D;
    t.remap = GCM_TEXTURE_REMAP_MODE(GCM_TEXTURE_REMAP_ORDER_XYXY, GCM_TEXTURE_REMAP_COLOR_B, GCM_TEXTURE_REMAP_COLOR_B, GCM_TEXTURE_REMAP_COLOR_B,
                                     GCM_TEXTURE_REMAP_COLOR_B, GCM_TEXTURE_REMAP_TYPE_REMAP, GCM_TEXTURE_REMAP_TYPE_REMAP,
                                     GCM_TEXTURE_REMAP_TYPE_REMAP, GCM_TEXTURE_REMAP_TYPE_REMAP); /* all from the byte */
    t.width = part ? FILM_W / 2 : FILM_W;
    t.height = part ? FILM_H / 4 : FILM_H;
    t.depth = 1;
    t.location = GCM_LOCATION_RSX;
    t.pitch = LINE;
    t.offset = filmAt[number % FILMS];
    if (part) {
        t.offset += LINE * FILM_H + (part - 1) % 2 * (LINE / 2) * (FILM_H / 2) + (part - 1) / 2 * (LINE / 2);
    }
    rsxLoadTexture(rsx, unit, &t);
    rsxTextureControl(rsx, unit, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
    rsxTextureFilter(rsx, unit, 0, part ? GCM_TEXTURE_LINEAR : GCM_TEXTURE_NEAREST, part ? GCM_TEXTURE_LINEAR : GCM_TEXTURE_NEAREST,
                     GCM_TEXTURE_CONVOLUTION_QUINCUNX);
    rsxTextureWrapMode(rsx, unit, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

/* the corners of both programs: place[0..3] for movie.fp, by odd + 2 * alone, place[4] for cubic.fp */
static float (*moviePlaces(void))[4][7][4]
{
    /* the PS2's decoder: Y, U and V to red, green and blue, less 16 for Y and 128 for the others */
    static const float y = 149 / 128.0f, u[4] = {0, -25 / 64.0f, 129 / 64.0f, 149 / 128.0f}, v[4] = {51 / 32.0f, -13 / 16.0f, 0, 981 / 8192.0f};
    static const float cubic[4][4] = {{-0.5f, 1.5f, -1.5f, 0.5f}, {1, -2.5f, 2, -0.5f}, {-0.5f, 0, 0.5f, 0}, {0, 1, 0, 0}};
    static float (*place)[4][7][4];
    float across = tvHeight >= 720 ? 1 : WHOLE_W / (float)tvWidth, down = tvHeight >= 720 ? 1 : WHOLE_H / (float)tvHeight, less[4];
    u32 at;
    int i, j;

    if (place) {
        return place;
    }
    place = local(5 * sizeof *place, &at);
    for (j = 0; j < 3; j++) {
        less[j] = -(16 * y + 128 * (u[j] + v[j])) / 255;
    }
    less[3] = 213 / 8192.0f;
    for (i = 0; i < 16; i++) {
        float (*c)[4] = place[i / 4][i % 4];
        int right = i % 4 == 1 || i % 4 == 2, low = i % 4 >= 2, odd = i / 4 % 2;
        float px = FILM_X + right * WHOLE_W, py = FILM_Y + low * WHOLE_H;
        float at[4] = {right ? across : -across, low ? -down : down, 0, 1};
        float uv[4] = {px / FILM_W, py / FILM_H, (py - odd) / 2, 1}; /* the third: 1/4 past a whole number on lines it has, else 3/4 */
        /* each half picture has its own lines of colours; they lie on every second pixel, 1/4 (even) and 3/4 (odd) of the way to its next line.
         * Then: 1 for no pictures around it, so that they don't count */
        float colors[4] = {(px / 2 + 0.25f) / (FILM_W / 2), (py / 4 + (odd ? -0.25f : 0.25f)) / (FILM_H / 4), i / 8, 0.5f};
        float weights[4] = {5570 / 32768.0f, 3801 / 32768.0f, 1016 / 32768.0f, 1.0f / FILM_H};

        memcpy(c[0], at, sizeof at);
        memcpy(c[1], uv, sizeof uv);
        memcpy(c[2], u, sizeof u);
        memcpy(c[3], v, sizeof v);
        memcpy(c[4], less, sizeof less);
        memcpy(c[5], colors, sizeof colors);
        memcpy(c[6], weights, sizeof weights);
    }
    across = movieW() / (float)tvWidth;
    for (i = 0; i < 4; i++) {
        int right = i == 1 || i == 2, low = i >= 2;
        float at[4] = {right ? across : -across, low ? -1 : 1, 0, 1}, pixel[4] = {right * WHOLE_W - 0.5f, low * WHOLE_H - 0.5f, 0, 1};
        float size[4] = {1.0f / WHOLE_W, 1.0f / WHOLE_H, 0.8f, 0};

        memcpy(place[4][i][0], at, sizeof at);
        memcpy(place[4][i][1], pixel, sizeof pixel);
        memcpy(place[4][i][2], size, sizeof size);
        memcpy(place[4][i][3], cubic, sizeof cubic);
    }
    return place;
}

int movieDropped; /* for tests/console.c */

void movieField(int odd)
{
    float (*place)[4][7][4];
    gcmTexture t;
    int i, alone, before, after;

    sysUtilCheckCallback();
    if (!filmNow) {
        return;
    }
    if ((int)(screenSent - gcmGetControlRegister()->ref) >= 2) { /* two are still waiting for the TV: else the picture would stay behind the sound */
        movieDropped++;
        return;
    }
    place = moviePlaces();
    alone = filmNow == 1 || filmLast == filmNow;
    before = alone ? filmNow : filmNow - 1;
    after = alone ? filmNow : filmNow + 1;
    movieLeft = 2;
    screenRoom();
    gcmSetWaitFlip(rsx);
    rsxSetWaitForIdle(rsx);
    if (tvHeight >= 720) {
        screenPart(wholeAt, WHOLE_W * 4, WHOLE_W, WHOLE_H, WHOLE_W);
    } else {
        screenPart(tvAt[tvNext], tvWidth * 4, tvWidth, tvHeight, tvWidth);
    }
    plain();
    rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
    filmTexture(0, filmNow, 0);
    filmTexture(1, before, 0);
    filmTexture(2, after, 0);
    filmTexture(3, odd ? filmNow : before, 0);
    filmTexture(4, odd ? after : filmNow, 0);
    filmTexture(5, filmNow, 1 + 2 * odd);
    filmTexture(6, filmNow, 2 + 2 * odd);
    quad(place[odd + 2 * alone], movie_fp, movieAt);
    for (i = 1; i < 7; i++) {
        rsxTextureControl(rsx, i, GCM_FALSE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
    }
    if (tvHeight >= 720) {
        rsxSetWaitForIdle(rsx);
        screenPart(tvAt[tvNext], tvWidth * 4, tvWidth, tvHeight, tvWidth);
        rsxInvalidateTextureCache(rsx, GCM_INVALIDATE_TEXTURE);
        memset(&t, 0, sizeof t);
        t.format = 0x80 | GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN;
        t.mipmap = 1;
        t.dimension = GCM_TEXTURE_DIMS_2D;
        t.remap = 0xaae4;
        t.width = WHOLE_W;
        t.height = WHOLE_H;
        t.depth = 1;
        t.location = GCM_LOCATION_RSX;
        t.pitch = WHOLE_W * 4;
        t.offset = wholeAt;
        rsxLoadTexture(rsx, 0, &t);
        rsxTextureControl(rsx, 0, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
        rsxTextureFilter(rsx, 0, 0, GCM_TEXTURE_NEAREST, GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
        quad(place[4], cubic_fp, cubicAt);
    }
    gcmSetFlip(rsx, tvNext);
    rsxSetReferenceCommand(rsx, ++screenSent);
    tvNext ^= 1;
    rsxFlushBuffer(rsx);
}

static void begin(void)
{
    screenRoom();
    screenTarget(pictureAt, WIDTH, HEIGHT);
    rsxSetDepthWriteEnable(rsx, GCM_TRUE);
    rsxSetClearColor(rsx, background);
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
    const unsigned int rgba = *(unsigned int *)((char *)db + (id & 1 ? 0x1F0 : 0x100)); /* sceGsDBuff's clear.rgbaq, its low half */

    listWait();
    sysUtilCheckCallback();
    if (rsx) {
        show();
    } else {
        start();
    }
    background = 255u << 24 | (rgba & 255) << 16 | (rgba & 0xFF00) | (rgba >> 16 & 255); /* 128 is all of the alpha */
    begin();
    rsxFlushBuffer(rsx);
    return 0;
}

/* for tests: the TV's picture that was drawn last, xRGB */
void *screenTv(unsigned int *bytes)
{
    *bytes = tvWidth * tvHeight * 4;
    listWait();
    rsxFinish(rsx, ++screenSent);
    return tv[!tvNext];
}

/* for tests: the picture as drawn (512x448) or shown (512x224) as it is now, xRGB */
void *screenPicture(int asShown, unsigned int *bytes)
{
    *bytes = PICTURE_W * (asShown ? SHOWN_H : PICTURE_H) * 4;
    listWait();
    if (rsx) {
        rsxFinish(rsx, ++screenSent);
    }
    return asShown ? shown : picture;
}
