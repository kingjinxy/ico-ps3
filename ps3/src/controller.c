/*
 * The controllers: the scePad* calls. The PS3's buttons, sticks and pressures come in the PS2's order, so they are only
 * copied. A controller starts as digital and becomes an analog one when the game asks, as a DualShock 2 does.
 *
 * Different from the PS2: every PS3 controller counts as a DualShock 2, also one without pressure or vibration.
 *
 * For tests without hands: if SCRIPT exists, it plays as the first controller. Each line is "READS BUTTONS [LX LY [RX RY]]": for how
 * many reads (one a frame) to hold what. BUTTONS is in hex, first the PS2's byte with the arrows, then the one with the
 * shapes (0040 is cross, 0800 start); the sticks go from 0 to 255, 128 is the middle. After the last line nothing is held.
 */
#include <string.h>

#define SCRIPT "/dev_hdd0/ico/pad.txt"
enum { PORTS = 2, DISCONNECTED = 0, STABLE = 6, PRESSURE = 1 << 1 };

extern int ioPadInit(unsigned int max);
extern int ioPadGetInfo2(void *info);
extern int ioPadGetData(unsigned int port, void *data);
extern int ioPadSetPortSetting(unsigned int port, unsigned int setting);
extern unsigned int ioPadSetActDirect(unsigned int port, void *motors);
extern int open(const char *path, int flags, ...);
extern long read(int fd, void *buf, unsigned long n);
extern int close(int fd);
extern long lseek(int fd, long pos, int from);
extern void *memalign(unsigned long align, unsigned long size);

static struct {
    int analog, press;
    unsigned char last[32]; /* the PS3 only hands out data when it changed */
} pads[PORTS];
static char *line;
static int left, held, stick[4]; /* LX LY RX RY */
int padRecord; /* set by tests/console.c: the real controller, but read as a script would be, so that a script can repeat it */

int scePadInit(int mode)
{
    int fd = padRecord ? -1 : open(SCRIPT, 0);

    if (padRecord) {
        line = "";
        stick[0] = stick[1] = stick[2] = stick[3] = 128;
    } else if (fd >= 0) {
        long size = lseek(fd, 0, 2);
        line = memalign(16, size + 1);
        lseek(fd, 0, 0);
        line[read(fd, line, size)] = 0;
        close(fd);
    }
    return ioPadInit(7) == 0;
}

int scePadPortOpen(int port, int slot, void *buf)
{
    memset(pads[port].last, 0, 32);
    pads[port].last[2] = pads[port].last[3] = 0xFF;
    memset(pads[port].last + 4, 128, 4);
    return 1;
}

int scePadGetState(int port, int slot)
{
    struct {
        unsigned int max, connected, info, status[7], setting[7], capability[7], type[7];
    } info;

    if (line) {
        return port == 0 ? STABLE : DISCONNECTED;
    }
    if (ioPadGetInfo2(&info) != 0 || !(info.status[port] & 1)) {
        pads[port].analog = pads[port].press = 0;
        return DISCONNECTED;
    }
    return STABLE;
}

/* the script's next number (not strtol: the C library writes 8-byte pointers) */
static int number(int base)
{
    int n = 0;

    while (*line == ' ' || *line == '\n') {
        line++;
    }
    for (; *line > ' '; line++) {
        n = n * base + (*line <= '9' ? *line - '0' : (*line | 32) - 'a' + 10);
    }
    while (*line == ' ') {
        line++;
    }
    return n;
}

/* the script's next read, in the PS3's form */
static void scriptRead(unsigned short *button)
{
    int i;

    if (padRecord) {
        struct {
            int len;
            unsigned short button[64];
        } now;
        memset(&now, 0, sizeof now);
        if (ioPadGetData(0, &now) == 0 && now.len > 0) { /* else as before */
            held = (now.button[2] & 0xFF) << 8 | (now.button[3] & 0xFF);
            stick[2] = now.button[4], stick[3] = now.button[5], stick[0] = now.button[6], stick[1] = now.button[7];
        }
        left = 1;
    }
    while (left == 0 && *line) {
        left = number(10);
        held = number(16);
        for (i = 0; i < 4; i++) {
            stick[i] = *line > ' ' ? number(10) : 128;
        }
    }
    if (left == 0) {
        held = 0, stick[0] = stick[1] = stick[2] = stick[3] = 128;
    } else {
        left--;
    }
    button[2] = held >> 8, button[3] = held & 0xFF;
    button[4] = stick[2], button[5] = stick[3], button[6] = stick[0], button[7] = stick[1];
}

/* for tests/console.c */
int scriptOver(void) { return !padRecord && line && !*line && left == 0; }

int scePadRead(int port, int slot, void *data)
{
    struct {
        int len;
        unsigned short button[64];
    } pad;
    unsigned char *last = pads[port].last;
    int i;

    if (scePadGetState(port, slot) == DISCONNECTED) {
        return 0;
    }
    memset(&pad, 0, sizeof pad);
    if (line && port == 0) {
        scriptRead(pad.button);
        for (i = 0; i < 12; i++) { /* a held button is pressed all the way */
            static const unsigned short mask[12] = {0x2000, 0x8000, 0x1000, 0x4000, 0x10, 0x20,
                                                    0x40,   0x80,   4,      8,      1,    2};
            pad.button[8 + i] = held & mask[i] ? 255 : 0;
        }
        pad.len = 24;
    } else if (ioPadGetData(port, &pad) != 0) {
        return 0;
    }
    if (pad.len > 0) {
        last[2] = ~pad.button[2];
        last[3] = ~pad.button[3];
        for (i = 4; i < 20; i++) {
            last[i] = pad.button[i];
        }
    }
    last[1] = !pads[port].analog ? 0x41 : pads[port].press ? 0x79 : 0x73;
    memcpy(data, last, 32);
    return 32;
}

/* 1: the kind of controller now (4 digital, 7 DualShock); 2: the same for other kinds; 4: how many kinds it can be */
int scePadInfoMode(int port, int slot, int what, int index)
{
    int kind = pads[port].analog ? 7 : 4;
    return what == 1 ? kind : what == 2 ? (kind == 7 ? 7 : 0) : 2;
}

int scePadSetMainMode(int port, int slot, int mode, int lock)
{
    pads[port].analog = mode;
    return 1;
}

int scePadInfoPressMode(int port, int slot)
{
    return 1;
}

int scePadEnterPressMode(int port, int slot)
{
    ioPadSetPortSetting(port, PRESSURE);
    pads[port].press = 1;
    return 1;
}

/* the last request is always finished */
int scePadGetReqState(int port, int slot)
{
    return 0;
}

/* two motors: the small one on or off, the large one 0 to 255, in the PS3's order */
int scePadInfoAct(int port, int slot, int motor, int what)
{
    return 2;
}

int scePadSetActAlign(int port, int slot, char *order)
{
    return 1;
}

int scePadSetActDirect(int port, int slot, unsigned char *motor)
{
    unsigned char act[8] = {0};
    act[0] = motor[0], act[1] = motor[1];
    if (!line || (padRecord && port == 0)) {
        ioPadSetActDirect(port, act);
    }
    return 1;
}
