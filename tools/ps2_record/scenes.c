/* The PS2 game plays its cutscenes by itself: the same ps3/tests/scenes.c as on the PS3, put into the original program by scenes.py, which sends the
 * calls listed there to __wrap_... here. Compiled with the game's own compiler. Each frame leaves a Row, each event a line of text, for scenes.py. */
typedef struct {
    unsigned int frame, screens, stage, layout;
    unsigned int work;  /* the EE's cycles (294.912 MHz) from reading the controller to the end of the frame before, interrupts included */
    unsigned int event; /* bytes of text written so far */
    float x, z;         /* the boy */
} Row;

extern int stage_no, current_layout_id, lock_execIcoMisc, vsyncCount;
extern unsigned int boyGObj;
extern int systemStatus[];
int sprintf(char *s, const char *format, ...);
int __real_scePadRead(int port, int slot, unsigned char *data);
void __real_gsb_TakeSnap(void);
static void put(const char *s, int n);
static void end(const char *s);
#define SCENES
#include "../../ps3/tests/scenes.c"

enum { ROWS = 4096, TEXT = 16384 };
extern struct {
    unsigned int rows, text; /* written so far */
    Row row[ROWS];
    char line[TEXT];
    volatile int held; /* the shot the game waits at; scenes.py sets it to 0 once it is saved */
} out; /* at 0xC8000 */
static const int shots[] = {SHOTS};

static unsigned int began, work;
static unsigned int cycles(void)
{
    unsigned int t;
    __asm__ __volatile__("mfc0 %0, $9" : "=r"(t));
    return t;
}

static void put(const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        out.line[(out.text + i) % TEXT] = s[i];
    }
    out.text += n;
}

static void end(const char *s)
{
    put(s, 6);
    step = 0, scene = 1 << 20; /* scenes.py ends the emulator */
}

void __wrap_gsb_TakeSnap(void) /* the last call of the game's frame */
{
    __real_gsb_TakeSnap();
    work = cycles() - began;
}

int __wrap_scePadRead(int port, int slot, unsigned char *data)
{
    int i, r;
    if (port != 0) {
        return __real_scePadRead(port, slot, data);
    }
    {
        Row *w = &out.row[out.rows % ROWS];
        float p[4];
        p[0] = p[2] = 0;
        if (boyGObj && *(unsigned int *)(boyGObj + 0x15C)) {
            __real_GetRootPosition(p, (void *)boyGObj);
        }
        w->frame = lock_execIcoMisc, w->screens = vsyncCount, w->stage = stage_no, w->layout = current_layout_id;
        w->work = work, w->event = out.text, w->x = p[0], w->z = p[2];
        out.rows++;
    }
    r = __real_scePadRead(port, slot, data);
    data[0] = 0, data[1] = 0x73, data[2] = data[3] = 0xFF;
    for (i = 4; i < 8; i++) {
        data[i] = 128;
    }
    for (; i < 20; i++) {
        data[i] = 0;
    }
    if (scene < 1 << 20) {
        scenesFrame(data);
    }
    {   /* frame since the scene came to this room, as SHOT names them on the PS3 */
        static int start, last;
        int now = step == 3 && current_layout_id == 55 ? scene * 100 + stage_no : last;
        if (now != last) {
            last = now, start = lock_execIcoMisc;
        }
        for (i = 0; i < sizeof shots / sizeof *shots; i++) {
            if (step == 3 && shots[i] == (scene + 1) * 1000000 + stage_no * 10000 + lock_execIcoMisc - start) {
                int from = vsyncCount;
                while (*(volatile int *)&vsyncCount - from < 4) { /* until all that was sent is drawn */
                }
                out.held = shots[i];
                while (out.held) {
                }
            }
        }
    }
    began = cycles();
    return r ? r : 32;
}
