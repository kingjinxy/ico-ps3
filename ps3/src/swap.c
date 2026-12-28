/* The game's data files are little-endian. swapFile() turns one around in memory, once, right after it is read.
   Nearly everything in them is a 4-byte number (or an 8-byte one, which ptr32.cc keeps low word first), so a file is swapped
   as 4-byte words first; what is not a word (names,
   colours, 2-byte numbers) is then put right by the shape of its type. Of the sound files only the banks' headers (hd) have numbers. */
#include "swap.h"
#include <string.h>

typedef unsigned int u32;

static char *base;
#ifndef SWAP_TEST /* the PC test in ps3/build/ defines these: PS3 memory there is big-endian too, but the PC is not */
#define W(ofs) (*(u32 *)(base + (ofs)))
#define SET(ofs, v) (W(ofs) = (v))
#endif

/* tests/width.c: how large the numbers at ofs are */
#ifdef WIDTH_CHECK
#define ARE(size, ofs, n) widthMark(base + (ofs), n, size)
extern void widthMark(void *p, int n, int size);
#else
#define ARE(size, ofs, n) ((void)0)
#endif

/* each of these takes words that were already swapped */
static void bytes(u32 ofs, int n) /* n bytes that are not numbers */
{
    ARE(1, ofs, n);
    for (; n > 0; n -= 4, ofs += 4)
        SET(ofs, __builtin_bswap32(W(ofs)));
}

static void halves(u32 ofs, int n) /* n bytes of 2-byte numbers */
{
    ARE(2, ofs, n);
    for (; n > 0; n -= 4, ofs += 4)
        SET(ofs, W(ofs) << 16 | W(ofs) >> 16);
}

static void bytesHalf(u32 ofs) /* two bytes, then a 2-byte number */
{
    u32 v = W(ofs);

    ARE(1, ofs, 2);
    ARE(2, ofs + 2, 2);
    SET(ofs, v << 24 | (v & 0xFF00) << 8 | v >> 16);
}

/* a TIM2 picture: only its headers, pixels and palette stay in the PS2's order */
void swapTexture(void *p)
{
    static const unsigned char mipSize[8] = {0, 0, 32, 32, 32, 48, 48, 48}; /* Texture.c's mipmap_header_size */
    u32 i, mip, head;

    base = p;
    ARE(4, 0, 0x40);
    for (i = 0; i < 0x40; i += 4)
        SET(i, __builtin_bswap32(W(i)));
    bytes(0, 4);
    bytesHalf(4);
    halves(0x1C, 4);
    bytes(0x20, 4);
    head = W(0x1C) >> 16;
    mip = mipSize[W(0x20) >> 16 & 7];
    halves(0x24, 4);
    ARE(4, 0x40, 0x10 + head - 0x40);
    for (i = 0x40; i < 0x10 + head; i += 4)
        SET(i, __builtin_bswap32(W(i)));
    if (head > 0x30 + mip) { /* the game's own block, "ICO" */
        bytes(0x40 + mip, 4);
        halves(0x40 + mip + 0x3C, 4);
    }
}

static void model(void)
{
    u32 i, j, n, obj, s;

    bytes(0, 4);
    for (i = 0; i < W(8); i++) {
        obj = W(W(4) + i * 4);
        bytes(obj, 0x84); /* name, "OBJH" */
        if (W(obj + 0xC0))
            bytes(W(obj + 0xC0), W(obj + 0xC4) * 4); /* colours */
        for (j = 0; j < W(obj + 0xD4); j++)
            bytes(W(obj + 0xD0) + j * 16, 12); /* material: all but the alpha */
        for (j = 0; j < W(obj + 0xE4); j++)
            bytes(W(obj + 0xE0) + j * 0x90, 132); /* texture name */
        for (j = 0; j < W(obj + 0x104); j++) {
            s = W(W(obj + 0x100) + j * 4);
            do { /* a count, then that many 16-byte vertices of 2-byte indices */
                n = W(s) & 0xFFFF;
                halves(s, 4);
                halves(s + 16, n * 16);
                s += n * 16 + 16;
            } while (n);
        }
    }
}

static void motion(void)
{
    u32 frames = W(0), types = W(8), nodes = W(12), i, j, n, type;

    for (n = 0; W(nodes + n * 4); n++)
        ;
    for (i = 0; i < n; i++) {
        u32 p = W(nodes + i * 4);

        type = W(types + i / 4 * 4) >> i % 4 * 8 & 0xFF;
        switch (type) {
        case 1: /* {node, sign, -, -, three floats} a frame */
            for (j = 0; j < frames; j++)
                bytes(p + j * 16, 4);
            break;
        case 4: /* {node, sign, three 2-byte numbers} a frame */
            for (j = 0; j < frames; j++) {
                bytesHalf(p + j * 8);
                halves(p + j * 8 + 4, 4);
            }
            break;
        case 2: /* the node bytes by frame, then one of the above for all frames */
            bytes(W(p), frames);
            bytes(p + 4, 4);
            break;
        case 5:
            bytes(W(p), frames);
            bytesHalf(p + 4);
            halves(p + 8, 4);
            break;
        case 3: /* the same with the last number by frame too */
            bytes(W(p), frames);
            bytes(p + 8, 4);
            break;
        case 6:
            bytes(W(p), frames);
            halves(W(p + 4), frames * 2);
            bytesHalf(p + 8);
            halves(p + 12, 4);
            break;
        }
    }
    bytes(types, n);
}

static void collision(int size)
{
    u32 i, lo = size, hi = 0, p;

    bytes(0, 8);
    for (i = 0; i < W(8); i++)
        halves(W(0x10) + i * 0x50 + 0x44, 4); /* the angle */
    /* 32 x 32 lists of 2-byte numbers for the walls, then for the floors */
    for (i = 0; i < 2048; i++) {
        p = W(W(0x18 + i / 1024 * 4) + i % 1024 * 4);
        if (p && p < lo)
            lo = p;
        if (p > hi)
            hi = p;
    }
    if (hi) {
        for (p = hi; (int)(W(p & ~3) << (p & 2 ? 0 : 16)) >= 0; p += 2)
            ;
        halves(lo & ~3, p + 2 - (lo & ~3));
    }
}

static void vibration(int size)
{
    u32 voices;

    halves(0, 12); /* three times a count and where the table is, in words */
    voices = (W(8) & 0xFFFF) * 4;
    bytes(voices, size - voices); /* the last table, 4 bytes a voice, then the byte strings the first two point to */
}

static void animation(void)
{
    u32 d, e, p;

    bytes(0, 4);
    bytes(8, 4);
    for (d = W(12); d; d = W(d + 0x24)) {
        halves(d, 4);
        bytes(d + 4, 32);
        halves(d + 0x44, 4);
        for (e = W(d + 0x28); e && W(e + 4); e += 8) {
            halves(e, 4);
            p = W(e + 4);
            switch (W(e) >> 16) {
            case 4: /* a colour */
                bytes(p, 4);
                break;
            case 9: /* a lightning point */
                halves(p, 4);
                break;
            case 8: /* BgaLightningDef */
                halves(p, 4);
                bytes(p + 4, 4);
                halves(p + 0x2C, 4);
                break;
            }
        }
    }
}

/* one frame of streamed motion: 4 bytes, three floats, 8 bytes a node (two bytes, three 2-byte numbers), floats */
void swapStreamMotion(void *p, int size)
{
    u32 *w = p;
    unsigned short *h = p;
    int i, nodes = 4 + ((unsigned char *)p)[2] * 2;

    for (i = 1; i < size / 4; i++)
        if (i < 4 || i >= nodes)
            w[i] = __builtin_bswap32(w[i]);
    for (i = 8; i < nodes * 2; i++)
        if (i % 4)
            h[i] = __builtin_bswap16(h[i]);
}

static void turn(unsigned short *h, int n)
{
    ARE(2, (char *)h - base, n * 2);
    while (n--) {
        *h = __builtin_bswap16(*h);
        h++;
    }
}

/* a sound bank's header: 32 words, among them where the tables are; tables of a last number and that many places */
static void sounds(void)
{
    u32 *w = (u32 *)base;
    unsigned short *t, *u;
    unsigned char *tones;
    int i;

    ARE(4, 0, 128);
    for (i = 0; i < 32; i++)
        w[i] = __builtin_bswap32(w[i]);
    t = (unsigned short *)(base + w[7]); /* programs, each with its sounds; their notes are bytes */
    turn(t, 1);
    turn(t + 1, t[0] + 1);
    for (i = 1; i < t[0] + 2; i++) {
        if (t[i] != 0xFFFF) {
            u = t + t[i] / 2;
            turn(u, 1);
            turn(u + 1, u[0] + 1);
        }
    }
    if (w[9] == 0xFFFFFFFF)
        return;
    t = (unsigned short *)(base + w[9]); /* groups of tones: 8 bytes, then 16 for each tone, with three 2-byte numbers from the fifth */
    turn(t, 1);
    turn(t + 1, t[0] + 1);
    for (i = 1; i < t[0] + 2; i++) {
        if (t[i] != 0xFFFF) {
            int n;
            tones = (unsigned char *)t + t[i];
            for (n = tones[7] - tones[6]; n >= 0; n--)
                turn((unsigned short *)(tones + 8 + n * 16 + 4), 3);
        }
    }
}

void swapFile(char *name, void *p, int size)
{
    char *ext = strrchr(name, '.');
    int i;

#define IS(s) (strcmp(ext, "." s) == 0)
    if (ext == 0)
        return;
    if (IS("tm2")) {
        swapTexture(p);
        return;
    }
    if (IS("hd")) {
        base = p;
        sounds();
        return;
    }
    if (!(IS("p2o") || IS("p2c") || IS("p2g") || IS("plo") || IS("p2v") || IS("p2s") || IS("mob") || IS("cl") ||
          IS("skb") || IS("bga") || IS("cam") || IS("pef") || IS("svd") || IS("gcm") || IS("ssb")))
        return;
    base = p;
    ARE(4, 0, size);
    for (i = 0; i + 4 <= size; i += 4)
        SET(i, __builtin_bswap32(W(i)));
    if (IS("mob"))
        motion();
    else if (IS("cl"))
        collision(size);
    else if (IS("bga"))
        animation();
    else if (IS("svd"))
        vibration(size);
    else if (IS("cam"))
        bytes(0, 4);
    else if (IS("pef")) {
        halves(0x0C, 4);
        halves(0x20, 4);
        halves(0x88, 4);
    } else if (IS("gcm")) {
        for (i = 0; i < W(8); i++)
            bytes(16 + i * 76, 32); /* the group's name */
    } else if (ext[1] == 'p')
        model();
}
