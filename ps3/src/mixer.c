/*
 * The PS2's sound driver (SNDN2DRV.IRX) and the parts of its sound chip that ICO uses, in software (docs/sound.md).
 * Sony's library (sce/libsndn2/sound.c) sends a list of commands 60 times a second; mixer_mix makes 48 kHz stereo of them.
 * The chip's rules, its smoothing table and the reverb's settings are from psx-spx (the PS1's chip, which the PS2 has twice);
 * the reverb's settings are the same in the disc's LIBSD.IRX.
 *
 * Known differences: a voice starts at once, the chip needs a few samples; copies to the chip's memory take no time;
 * no noise, vibrato, volume slides or pitch from another voice, which the game never uses.
 */
#include <string.h>
#include "mixer.h"

#define CORES 2
#define VOICES 24
#define RAM 0x200000

enum { OFF, ATTACK, DECAY, SUSTAIN, RELEASE };

typedef struct {
    unsigned start, block, loop; /* bytes in the chip's memory */
    int pos;                     /* in the block, 12 bits of fraction */
    int old, older;              /* the decoder's last two samples */
    int s[3 + 28];               /* the three samples before the block, and the block */
    int flags;
    int left, right, pitch, adsr1, adsr2;
    int phase, level, counter;
} Voice;

typedef struct {
    Voice v[VOICES];
    int wet;                                   /* which voices go to the reverb, one bit each */
    int left, right;                           /* main volume */
    int wetLeft, wetRight;                     /* the reverb's */
    unsigned end;                              /* of the reverb's memory */
    int reverb;                                /* on */
    int at;                                    /* the reverb's place in its memory, in samples */
    int turn, n;                               /* left or right; place in: */
    int in[2][128], out[2][128];               /* the last 64 samples, twice */
} Core;

typedef struct { /* the driver's own, for each voice */
    int on, channels;
    unsigned spu, size; /* the buffer in the chip's memory */
    unsigned ring, ringSize, read;
    int want, last; /* which half to fill: 2 the first, 1 the second */
} Stream;

typedef struct {
    int kind; /* 0x12 copy, 0x13 start */
    int a, b, channels;
    unsigned from, to, size;
} Job;

typedef struct { /* a movie's sound: samples in the PS2's second memory */
    unsigned end, buffer, size, at; /* end: stops there, if ever */
    int step;                       /* bytes to go on after 256 samples */
    int pitch, on;                  /* 1: 48 kHz, 2: half of that, ...; on: that while it plays, else 0 */
    int left, right;
} Movie;

static Movie movie[16];
static int movieOn, movieAt; /* place in: */
static short movieOut[2][256];

static unsigned char ram[RAM] __attribute__((aligned(16)));
static Core core[CORES];
static Stream stream[CORES][VOICES];
static Job job[128];
static unsigned jobIn, jobOut;
static int copying; /* 0x10000 + core << 8 + voice */
static int copied;  /* number of the last finished copy, for the game */
static int back[128];
static unsigned char *iopMemory;
static const unsigned char *pitches;

static const int gauss[512] = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 3, 3,
    3, 4, 4, 5, 5, 6, 7, 7, 8, 9, 9, 10, 11, 12, 13, 14,
    15, 16, 17, 18, 19, 21, 22, 24, 25, 27, 28, 30, 32, 33, 35, 37,
    39, 41, 44, 46, 48, 51, 53, 56, 58, 61, 64, 67, 70, 73, 77, 80,
    84, 87, 91, 95, 99, 103, 107, 111, 116, 120, 125, 130, 135, 140, 145, 150,
    156, 161, 167, 173, 179, 186, 192, 199, 205, 212, 219, 227, 234, 242, 250, 257,
    266, 274, 283, 291, 300, 309, 319, 328, 338, 348, 358, 369, 379, 390, 401, 412,
    424, 436, 448, 460, 473, 485, 498, 512, 525, 539, 553, 567, 582, 597, 612, 627,
    643, 659, 675, 692, 708, 726, 743, 761, 779, 797, 816, 835, 854, 874, 894, 914,
    935, 956, 977, 999, 1020, 1043, 1066, 1089, 1112, 1136, 1160, 1184, 1209, 1234, 1260, 1286,
    1312, 1339, 1366, 1394, 1422, 1450, 1479, 1508, 1537, 1567, 1598, 1628, 1660, 1691, 1723, 1756,
    1789, 1822, 1856, 1890, 1924, 1959, 1995, 2031, 2067, 2104, 2141, 2179, 2217, 2256, 2295, 2334,
    2374, 2415, 2456, 2497, 2539, 2582, 2624, 2668, 2712, 2756, 2801, 2846, 2892, 2938, 2985, 3032,
    3079, 3128, 3176, 3225, 3275, 3325, 3376, 3427, 3479, 3531, 3584, 3637, 3691, 3745, 3799, 3855,
    3910, 3967, 4023, 4081, 4138, 4197, 4255, 4315, 4374, 4435, 4495, 4557, 4619, 4681, 4744, 4807,
    4871, 4935, 5000, 5065, 5131, 5197, 5264, 5332, 5399, 5468, 5536, 5606, 5676, 5746, 5817, 5888,
    5959, 6032, 6104, 6177, 6251, 6325, 6400, 6475, 6550, 6626, 6702, 6779, 6856, 6934, 7012, 7091,
    7170, 7249, 7329, 7409, 7490, 7571, 7653, 7735, 7817, 7900, 7983, 8066, 8150, 8234, 8319, 8404,
    8489, 8575, 8661, 8748, 8834, 8922, 9009, 9097, 9185, 9273, 9362, 9451, 9541, 9630, 9720, 9811,
    9901, 9992, 10083, 10174, 10266, 10358, 10450, 10542, 10635, 10727, 10820, 10913, 11007, 11100, 11194, 11288,
    11382, 11476, 11571, 11665, 11760, 11855, 11950, 12045, 12140, 12236, 12331, 12427, 12522, 12618, 12714, 12809,
    12905, 13001, 13097, 13193, 13289, 13385, 13481, 13577, 13673, 13769, 13865, 13961, 14056, 14152, 14248, 14343,
    14439, 14534, 14630, 14725, 14820, 14915, 15010, 15104, 15199, 15293, 15387, 15481, 15575, 15669, 15762, 15855,
    15948, 16041, 16133, 16226, 16317, 16409, 16500, 16592, 16682, 16773, 16863, 16953, 17042, 17131, 17220, 17308,
    17396, 17484, 17571, 17658, 17744, 17830, 17916, 18001, 18086, 18170, 18254, 18337, 18420, 18502, 18584, 18665,
    18746, 18826, 18905, 18985, 19063, 19141, 19219, 19295, 19372, 19447, 19522, 19597, 19671, 19744, 19816, 19888,
    19959, 20030, 20100, 20169, 20238, 20306, 20373, 20439, 20505, 20570, 20634, 20698, 20760, 20822, 20884, 20944,
    21004, 21063, 21121, 21178, 21235, 21290, 21345, 21399, 21452, 21505, 21556, 21607, 21657, 21706, 21754, 21801,
    21848, 21893, 21938, 21982, 22025, 22066, 22107, 22148, 22187, 22225, 22262, 22299, 22334, 22369, 22402, 22435,
    22467, 22498, 22527, 22556, 22584, 22611, 22637, 22662, 22686, 22709, 22731, 22752, 22772, 22791, 22809, 22826,
    22842, 22857, 22872, 22885, 22897, 22908, 22918, 22927, 22935, 22942, 22948, 22953, 22957, 22960, 22962, 22963,
};

/* every second number of the reverb's filter up to its middle, which is 16384; the others are 0, and the second half mirrors the first */
static const int filter[10] = {-1, 2, -10, 35, -103, 266, -616, 1332, -2960, 10246};

/* the third studio, the only reverb of the game; offsets in units of 8 bytes on the PS1, of 4 samples here */
#define REVERB_SIZE 0x6FE0
enum { APF1 = 0x0E3 * 4, APF2 = 0x0A9 * 4 };
enum { IIR = 0x6F60, COMB1 = 0x4FA8, COMB2 = 0xBCE0 - 0x10000, COMB3 = 0x4510, COMB4 = 0xBEF0 - 0x10000,
       WALL = 0xA680 - 0x10000, VAPF1 = 0x5680, VAPF2 = 0x52C0, IN = -0x8000 };
static const int place[2][10] = {
    /* same side to and from, combs 1 to 4, other side to and from, all pass 1 and 2 */
    {0xDFB, 0xB59, 0xD09, 0xBD9, 0x7EC, 0x6EF, 0x8D9, 0x31D, 0x31C, 0x154},
    {0xB58, 0x8DA, 0xA3C, 0x973, 0x4B0, 0x3D2, 0x5E9, 0x5EA, 0x238, 0x0AA},
};

static int clamp(int x)
{
    return x < -0x8000 ? -0x8000 : x > 0x7FFF ? 0x7FFF : x;
}

/* ---- the chip ---- */

static void decode(Voice *v)
{
    static const int f1[8] = {0, 60, 115, 98, 122}, f2[8] = {0, 0, -52, -55, -60};
    const unsigned char *p = ram + v->block;
    int shift = p[0] & 15, a = f1[p[0] >> 4 & 7], b = f2[p[0] >> 4 & 7], i, x, old = v->old, older = v->older;
    int unit = 4096 >> (shift > 12 ? 9 : shift); /* times this: the PPU is slow at shifting by a variable */

    v->flags = p[1];
    if (v->flags & 4) {
        v->loop = v->block;
    }
    for (i = 0; i < 28; i++) {
        x = i & 1 ? p[2 + i / 2] >> 4 : p[2 + i / 2] & 15;
        x = clamp(((x ^ 8) - 8) * unit + ((a * old + b * older + 32) >> 6));
        older = old;
        old = v->s[3 + i] = x;
    }
    v->old = old;
    v->older = older;
}

static void phase(Voice *v, int to)
{
    v->phase = to;
    v->counter = 0;
}

/* One sample. Returns what the counter gains in each of the next ones; until it reaches 0x8000 nothing else happens. */
static int envelope(Voice *v)
{
    int down = 1, curve = 1, shift, step = 0, top = 0x1F, add, count, was = v->phase, event;

    switch (v->phase) {
    case ATTACK:
        down = 0;
        curve = v->adsr1 >> 15 & 1;
        shift = v->adsr1 >> 10 & 31;
        step = v->adsr1 >> 8 & 3;
        top = 0x7F;
        break;
    case DECAY:
        shift = v->adsr1 >> 4 & 15;
        break;
    case SUSTAIN:
        down = v->adsr2 >> 14 & 1;
        curve = v->adsr2 >> 15 & 1;
        shift = v->adsr2 >> 8 & 31;
        step = v->adsr2 >> 6 & 3;
        top = 0x7F;
        break;
    default:
        curve = v->adsr2 >> 5 & 1;
        shift = v->adsr2 & 31;
        break;
    }
    add = down ? step - 8 : 7 - step;
    add = shift < 11 ? add * (1 << (11 - shift)) : add;
    count = 0x8000 >> (shift > 11 ? shift - 11 : 0);
    if (curve && !down && v->level > 0x6000) {
        if (shift < 10) {
            add >>= 2;
        } else if (shift > 10) {
            count >>= 2;
        } else {
            add >>= 1;
            count >>= 1;
        }
    } else if (curve && down) {
        add = add * v->level >> 15;
    }
    if (count == 0 && (top == 0x7F ? shift << 2 | step : shift) != top) {
        count = 1;
    }
    v->counter += count;
    event = v->counter & 0x8000;
    if (event) {
        v->counter = 0;
        v->level += add;
        v->level = v->level < 0 ? 0 : v->level > 0x7FFF ? 0x7FFF : v->level;
    }
    if (v->phase == ATTACK && v->level == 0x7FFF) {
        phase(v, DECAY);
    } else if (v->phase == DECAY && v->level <= ((v->adsr1 & 15) + 1) << 11) {
        phase(v, SUSTAIN);
    } else if (v->phase == RELEASE && v->level == 0) {
        phase(v, OFF);
    }
    return event || v->phase != was ? 0x8000 : count;
}

enum { RUN = 256 };
static int dry[2][RUN], wet[2][RUN];

/* adds a voice's next samples to dry, and to wet if it goes to the reverb */
static void voice(Voice *v, int count, int toWet)
{
    int step = v->pitch > 0x3FFF ? 0x4000 : v->pitch, gain = 0x8000, n, i, x, l, r;
    const int *s;

    for (n = 0; n < count && v->phase != OFF; n++) {
        s = v->s + (v->pos >> 12);
        i = v->pos >> 4 & 255;
        x = (gauss[255 - i] * s[0] >> 15) + (gauss[511 - i] * s[1] >> 15) + (gauss[256 + i] * s[2] >> 15) + (gauss[i] * s[3] >> 15);
        if (v->counter + gain < 0x8000) {
            v->counter += gain;
        } else {
            gain = envelope(v);
        }
        x = x * v->level >> 15;
        l = x * v->left >> 15;
        r = x * v->right >> 15;
        dry[0][n] += l;
        dry[1][n] += r;
        if (toWet) {
            wet[0][n] += l;
            wet[1][n] += r;
        }
        v->pos += step;
        if (v->pos >= 28 << 12) {
            v->pos -= 28 << 12;
            memcpy(v->s, v->s + 28, 3 * sizeof v->s[0]);
            if (v->flags & 1) {
                v->block = v->loop;
                if (!(v->flags & 2)) {
                    v->level = 0;
                    phase(v, OFF);
                }
            } else {
                v->block = (v->block + 16) & (RAM - 1);
            }
            decode(v);
        }
    }
}

static void start(int c, int mask)
{
    int i;

    for (i = 0; i < VOICES; i++) {
        if (mask >> i & 1) {
            Voice *v = &core[c].v[i];
            v->block = v->loop = v->start & (RAM - 16);
            v->pos = v->old = v->older = v->level = 0;
            memset(v->s, 0, sizeof v->s);
            phase(v, ATTACK);
            decode(v);
        }
    }
}

static void stop(int c, int mask)
{
    int i;

    for (i = 0; i < VOICES; i++) {
        if ((mask >> i & 1) && core[c].v[i].phase != OFF) {
            phase(&core[c].v[i], RELEASE);
        }
    }
}

/* the 39 samples from s on, without the middle one */
static int fir(const int *s)
{
    int i, x = 0;

    for (i = 0; i < 10; i++) {
        x += filter[i] * (s[i * 2] + s[38 - i * 2]);
    }
    return x;
}

/* At 24 kHz, left and right in turns, with a filter on the way in and out. */
static void reverb(Core *c, int left, int right, int *outLeft, int *outRight)
{
    unsigned short *mem = (unsigned short *)(ram + c->end + 1 - REVERB_SIZE);
    const int *p = place[c->turn], *other = place[!c->turn];
    int n = c->n, in, x, y, side = c->turn, at = c->at;
    const int *s = c->in[side] + ((n - 38) & 63);

#define AT(offset) mem[at + (offset) - (at + (offset) >= REVERB_SIZE / 2 ? REVERB_SIZE / 2 : 0)]
#define GET(offset) ((AT(offset) ^ 0x8000) - 0x8000) /* with its sign: the PPU is slow at loading signed 2-byte numbers */
#define MUL(a, b) ((a) * (b) >> 15)
    c->in[0][n] = c->in[0][n + 64] = left;
    c->in[1][n] = c->in[1][n + 64] = right;
    in = MUL(IN, clamp((fir(s) + s[19] * 16384) >> 15));

    y = GET(p[0] * 4 - 1);
    x = clamp(((long long)(in + MUL(WALL, GET(p[1] * 4)) - y) * IIR >> 15) + y);
    y = GET(p[6] * 4 - 1);
    in = clamp(((long long)(in + MUL(WALL, GET(other[7] * 4)) - y) * IIR >> 15) + y);
    y = MUL(COMB1, GET(p[2] * 4)) + MUL(COMB2, GET(p[3] * 4)) + MUL(COMB3, GET(p[4] * 4)) + MUL(COMB4, GET(p[5] * 4));
    AT(p[0] * 4) = x;
    AT(p[6] * 4) = in;

    x = GET(p[8] * 4 - APF1);
    y = clamp(y - MUL(VAPF1, x));
    AT(p[8] * 4) = y;
    y = clamp(MUL(VAPF1, y) + x);
    x = GET(p[9] * 4 - APF2);
    y = clamp(y - MUL(VAPF2, x));
    AT(p[9] * 4) = y;
    y = clamp(MUL(VAPF2, y) + x);

    c->out[side][n] = c->out[side][n + 64] = y;
    c->out[!side][n] = c->out[!side][n + 64] = 0;
    n = (n - 38) & 63;
    /* every second sample is 0: the middle one on this side, all others on the other side */
    x = clamp(fir(c->out[side] + n) >> 14);
    y = c->out[!side][n + 19];
    *outLeft = MUL(side ? y : x, c->wetLeft);
    *outRight = MUL(side ? x : y, c->wetRight);
    c->n = (c->n + 1) & 63;
    c->turn = !c->turn;
    if (c->turn == 0) {
        c->at = (c->at + 1) % (REVERB_SIZE / 2);
    }
}

static unsigned char *iop(unsigned address)
{
    return iopMemory + ((address - (unsigned)iopMemory) & 0xFFFFFF);
}

/* the driver's own mixing for movies, 256 samples; sums wrap around, as there */
static void movieMix(void)
{
    int i, n;

    memset(movieOut, 0, sizeof movieOut);
    movieOn = movieAt = 0;
    for (i = 0; i < 16; i++) {
        Movie *m = &movie[i];
        const unsigned char *from;

        if (m->on && m->at == m->end) {
            m->on = 0;
        }
        if (!m->on) {
            continue;
        }
        if (m->at == m->size) {
            m->at = 0;
        }
        from = iop(m->buffer + m->at);
        for (n = 0; n < 256; n++) {
            const unsigned char *p = from + (n * 2 >> m->on) * 2;
            int x = ((p[0] | p[1] << 8) ^ 0x8000) - 0x8000;

            movieOut[0][n] += m->left * x >> 15;
            movieOut[1][n] += m->right * x >> 15;
        }
        m->at += m->step;
        movieOn = 1;
    }
}

void mixer_mix(short *out, int count)
{
    int c, i, n;

    for (; count > 0; count -= n, out += n * 2) {
        static int first[2][RUN]; /* the first core goes through the second, but not through its reverb */

        n = count < RUN ? count : RUN;
        for (c = 0; c < CORES; c++) {
            Core *k = &core[c];

            memset(dry, 0, sizeof dry);
            memset(wet, 0, sizeof wet);
            for (i = 0; i < VOICES; i++) {
                if (k->v[i].phase != OFF) {
                    voice(&k->v[i], n, k->wet >> i & 1);
                }
            }
            for (i = 0; i < n; i++) {
                int left = clamp(dry[0][i]), right = clamp(dry[1][i]), wetLeft, wetRight;

                if (c == 1) {
                    left += first[0][i];
                    right += first[1][i];
                    if (movieOn && movieAt == 256) {
                        movieMix();
                    }
                    if (movieOn) {
                        left += movieOut[0][movieAt] * 0x7FFF >> 15;
                        right += movieOut[1][movieAt++] * 0x7FFF >> 15;
                    }
                }
                if (k->reverb) {
                    reverb(k, clamp(wet[0][i]), clamp(wet[1][i]), &wetLeft, &wetRight);
                    left += wetLeft;
                    right += wetRight;
                }
                left = clamp(left) * k->left >> 15;
                right = clamp(right) * k->right >> 15;
                if (c == 0) {
                    first[0][i] = left * 0x7FFF >> 15;
                    first[1][i] = right * 0x7FFF >> 15;
                } else {
                    out[i * 2] = left;
                    out[i * 2 + 1] = right;
                }
            }
        }
    }
}

/* ---- the driver ---- */

/* a volume or pitch setting; bit 15, a slide, is never used */
static int volume(int x)
{
    return (short)(x << 1);
}

static void copy(unsigned to, const void *from, unsigned size)
{
    if (to < RAM && size <= RAM - to) {
        memcpy(ram + to, from, size);
    }
}

static int pitch(int notes, int range)
{
    int own = notes >> 24 & 255, note = notes >> 16 & 255, fine = (signed char)(notes >> 8), bend = notes & 255;
    int up = note >= own, n = up ? note - own : own - note, i, x;

    i = (up ? n % 12 : 12 - n % 12) * 16 + ((bend - 64) * (range >> 24 & 255) >> 2) + 208 + fine;
    x = i >= 0 && i < 620 ? pitches[i * 2] | pitches[i * 2 + 1] << 8 : 0;
    x = up ? x << n / 12 : x >> (n / 12 + 1);
    x = (unsigned)x * 441 / 480;
    return (unsigned)x * (range & 0xFFFF) >> 12 & 0xFFFF;
}

static void queue(int kind, int a, int b, const Stream *s, unsigned from, unsigned to)
{
    if (jobIn - jobOut < 128) {
        Job *j = &job[jobIn++ & 127];
        j->kind = kind;
        j->a = a;
        j->b = b;
        if (s != 0) {
            j->channels = s->channels;
            j->from = from;
            j->to = to;
            j->size = s->size / 2;
        }
    }
}

/* a stream's voice leaves: nothing more to do for it */
static void forget(int c, int i)
{
    int n;

    if (copying == (0x10000 | c << 8 | i)) {
        copying = 0;
    }
    for (n = 0; n < 128; n++) {
        Job *j = &job[n];
        if (j->kind == 0x12 && j->a == (c << 8 | i)) {
            memset(j, 0, sizeof *j);
        } else if (j->kind == 0x13) {
            *(c ? &j->b : &j->a) &= ~(1 << i);
        }
    }
}

static void command(const int *w)
{
    int n = w[1] >= 0 && w[1] < CORES * VOICES ? w[1] : 0, id = w[1] & 1, c, i;
    Voice *v = &core[n / VOICES].v[n % VOICES];
    Stream *s;

    switch (w[0]) {
    case 0x01:
        v->left = volume(w[2]);
        v->right = volume(w[3]);
        break;
    case 0x02:
        v->adsr1 = w[2] & 0xFFFF;
        v->adsr2 = w[3] & 0xFFFF;
        break;
    case 0x03:
        v->start = w[2];
        break;
    case 0x04:
        v->pitch = pitch(w[2], w[3]);
        break;
    case 0x0A:
        start(0, w[2]);
        start(1, w[3]);
        break;
    case 0x0B:
        stop(0, w[2]);
        stop(1, w[3]);
        break;
    case 0x0C:
        core[0].wet = w[2];
        core[1].wet = w[3];
        break;
    case 0x14:
        core[id].end = (w[2] & (RAM - 1)) | 0x1FFFF;
        break;
    case 0x15:
        core[id].reverb = 1;
        core[id].wetLeft = core[id].wetRight = 0;
        break;
    case 0x16:
        core[id].wetLeft = (short)w[2];
        core[id].wetRight = (short)w[3];
        break;
    case 0x1F:
        stop(0, -1);
        stop(1, -1);
        break;
    case 0x20:
        copy((w[2] & 0xFFFF) << 8 | (w[3] >> 24 & 255), iop((w[1] & 255) << 16 | (w[2] >> 16 & 0xFFFF)), w[3] & 0xFFFFFF);
        copied = w[1] >> 8 & 0xFFFFFF;
        break;
    case 0x28:
        core[id].left = volume(w[2]);
        core[id].right = volume(w[3]);
        break;
    case 0x3C:
        memset(stream, 0, sizeof stream);
        memset(job, 0, sizeof job);
        break;
    case 0x3E:
        n = w[1] >> 24 & 255;
        if (n >= CORES * VOICES) {
            break;
        }
        v = &core[n / VOICES].v[n % VOICES];
        s = &stream[n / VOICES][n % VOICES];
        s->channels = w[1] >> 16 & 255;
        s->size = w[1] & 0xFF00;
        s->spu = (w[1] & 255) << 16 | (w[2] >> 16 & 0xFFFF);
        s->ringSize = (w[2] & 0xFFFF) << 8 | (w[3] >> 24 & 255);
        s->ring = w[3] & 0xFFFFFF;
        v->start = s->spu;
        v->adsr1 = 0x8080;
        v->adsr2 = 0x808A;
        break;
    case 0x3F:
        forget(n / VOICES, n % VOICES);
        memset(&stream[n / VOICES][n % VOICES], 0, sizeof(Stream));
        break;
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
        for (c = 0; c < CORES; c++) {
            for (i = 0; i < VOICES; i++) {
                if (!(w[1 + c] >> i & 1)) {
                    continue;
                }
                v = &core[c].v[i];
                s = &stream[c][i];
                if (w[0] == 0x40) {
                    v->left = volume(w[3] >> 16);
                    v->right = volume(w[3]);
                } else if (w[0] == 0x41) {
                    v->pitch = (w[3] << 12) / 48000 & 0xFFFF;
                } else if (w[0] == 0x42) {
                    queue(0x12, c << 8 | i, 2, s, s->ring, s->spu);
                } else {
                    forget(c, i);
                    s->on = s->read = s->want = s->last = 0;
                }
            }
        }
        if (w[0] == 0x42) {
            queue(0x13, w[1], w[2], 0, 0, 0);
        } else if (w[0] == 0x43) {
            stop(0, w[1]);
            stop(1, w[2]);
        }
        break;
    case 0x46:
    case 0x47:
        memset(movie, 0, sizeof movie);
        break;
    case 0x48:
        i = w[1] >> 24 & 15;
        movie[i].end = 0x200000; /* never */
        movie[i].step = w[1] & 0xFFFF;
        movie[i].pitch = w[1] >> 16 & 255;
        movie[i].buffer = w[2];
        movie[i].size = w[3];
        break;
    case 0x49:
        memset(&movie[w[1] & 15], 0, sizeof movie[0]);
        break;
    case 0x4D:
        movie[w[1] & 15].at = w[2];
        break;
    case 0x4A:
    case 0x4B:
    case 0x4C:
        for (i = 0; i < 16; i++) {
            if (!(w[1] >> i & 1)) {
                continue;
            }
            if (w[0] == 0x4A) {
                movie[i].left = w[2];
                movie[i].right = w[3];
            } else {
                movie[i].on = w[0] == 0x4B ? movie[i].pitch : 0;
            }
        }
        if (w[0] == 0x4B && !movieOn) {
            movieOn = 1;
            movieAt = 256;
        }
        break;
    /* not here: 0x4E, always with the setting that is built in, without reverb; 0x4F, which the game never sends */
    }
}

/* When a stream's voice plays one half of its buffer, the other is to be filled. */
static void halves(void)
{
    int c, i;

    for (c = 0; c < CORES; c++) {
        for (i = 0; i < VOICES; i++) {
            Stream *s = &stream[c][i];
            const Voice *v = &core[c].v[i];
            unsigned half = s->size / 2, now = v->block + 2 + (v->pos >> 13), to = s->spu;

            if (!s->on) {
                continue;
            }
            if (now > s->spu && now < s->spu + half) {
                s->want = 1;
                to += half;
            } else if (now > s->spu + half && now < s->spu + s->size) {
                s->want = 2;
            }
            if (s->want != s->last) {
                queue(0x12, c << 8 | i, s->want, s, s->ring + s->read, to);
                s->last = s->want;
            }
        }
    }
}

/* One copy a tick, and the starts that come before it. */
static void jobs(void)
{
    if (copying) {
        Stream *s = &stream[copying >> 8 & 1][copying & 255];
        if (s->ringSize != 0) {
            s->read = (s->read + s->size / 2 * s->channels) % s->ringSize;
        }
        copying = 0;
    }
    while (jobOut != jobIn) {
        Job j = job[jobOut & 127];
        int c, i;

        memset(&job[jobOut++ & 127], 0, sizeof j);
        if (j.kind == 0x13) {
            start(0, j.a);
            start(1, j.b);
            for (c = 0; c < CORES; c++) {
                for (i = 0; i < VOICES; i++) {
                    if ((c ? j.b : j.a) >> i & 1) {
                        stream[c][i].on = 1;
                        stream[c][i].want = stream[c][i].last = 0;
                    }
                }
            }
        } else if (j.kind == 0x12 && j.channels > 0) {
            unsigned piece = 2048 / j.channels, n;

            for (n = 0; n < j.size / piece; n++) {
                copy(j.to + n * piece, iop(j.from + n * 2048), piece);
            }
            if (j.to < RAM && j.size <= RAM - j.to) { /* the loop: from the first half's start to the second's end */
                ram[j.to + 1] = j.b == 2 ? 6 : 2;
                ram[j.to + j.size - 16 + 1] = j.b == 2 ? 2 : 3;
            }
            copying = 0x10000 | j.a;
            return;
        }
    }
}

void mixer_init(void *memory, const unsigned char *table)
{
    memset(ram, 0, sizeof ram);
    memset(core, 0, sizeof core);
    memset(stream, 0, sizeof stream);
    memset(job, 0, sizeof job);
    memset(movie, 0, sizeof movie);
    movieOn = 0;
    memset(back, 0, sizeof back);
    jobIn = jobOut = copying = copied = 0;
    core[0].end = 0x1DFFFF;
    core[1].end = 0x1FFFFF;
    iopMemory = memory;
    pitches = table;
}

int *mixer_tick(const int *cmd, int count)
{
    int c, i;

    for (i = 0; i < count; i++) {
        command(cmd + i * 4);
    }
    for (c = 0; c < CORES; c++) {
        for (i = 0; i < VOICES; i++) {
            back[c * VOICES + i] = core[c].v[i].level;
            back[0xC0 / 4 + c * VOICES + i] = stream[c][i].read;
        }
    }
    for (i = 0; i < 16; i++) {
        back[0x180 / 4 + i] = movie[i].at;
    }
    back[0x1C0 / 4] = copied;
    halves();
    jobs();
    return back;
}
