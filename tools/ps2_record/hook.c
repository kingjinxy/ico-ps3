/* Replaces the PS2 game's scePadRead during a replay: the controller answers as usual, then the script's buttons and sticks go in.
 * Loaded at 0xC0000, below the game; the script follows at 0xC1000. Built by record.py. */
typedef struct {
    unsigned int reads;
    unsigned short held;
    unsigned char lx, ly, rx, ry, pad[2];
} Line;

int original(int port, int slot, unsigned char *d);
__asm__(".text\n.set noreorder\n.globl original\noriginal:\n.word 0, 0\nj 0x2681b8\nnop\n.set reorder\n"); /* record.py puts
                                                                             the two instructions that the hook replaced here */

int hook(int port, int slot, unsigned char *d) __attribute__((section(".first")));
int hook(int port, int slot, unsigned char *d)
{
    static const unsigned short mask[12] = {0x2000, 0x8000, 0x1000, 0x4000, 0x10, 0x20, 0x40, 0x80, 4, 8, 1, 2};
    static Line *line = (Line *)0xC1000;
    static unsigned int n;
    Line l = {0, 0, 128, 128, 128, 128};
    int i, r = original(port, slot, d);

    if (r == 0 || port != 0) {
        return r;
    }
    if (line->reads != 0) {
        l = *line;
        if (++n == line->reads) {
            n = 0;
            line++;
        }
    }
    d[2] = ~(l.held >> 8), d[3] = ~l.held;
    d[4] = l.rx, d[5] = l.ry, d[6] = l.lx, d[7] = l.ly;
    for (i = 0; i < 12; i++) {
        d[8 + i] = l.held & mask[i] ? 255 : 0;
    }
    return r;
}
