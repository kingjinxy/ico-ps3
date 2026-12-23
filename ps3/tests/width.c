/*
 * Finds the places where the game reads memory in pieces of another size than it was written in, which gives another result
 * than on the PS2 (byte order). The compiler calls these functions before every load and store (the calls of its address
 * checker); each byte's last write is remembered, and every place that reads it differently is printed once.
 *
 * Not every hit is an error: a structure copied as 4-byte numbers, or one marked LITTLE, is fine. 8-byte numbers read as
 * 4-byte ones and the other way round are right on their own (ptr32.cc) and not reported.
 *
 * It also names the place that uses a null pointer (NULL), before that stops the program.
 *
 *   ps3/tests/width.sh builds the game with it; then run ps3/tests/width.py
 */
#define FROM 0x08000000u
#define SIZE 0x03000000u
#define NO __attribute__((no_sanitize_address))

extern int sprintf(char *, const char *, ...);
extern long write(int fd, const void *buf, unsigned long n);
extern void *__real_memcpy(void *, const void *, unsigned long);
extern void *__real_memset(void *, int, unsigned long);

static unsigned char last[SIZE]; /* 0: not by the game; else the size of the write */
static unsigned int seen[8192];
static unsigned int copyFrom, copySize; /* a structure being copied: the load comes just before the store */

#define AT(p) ((unsigned int)(unsigned long)(p) - FROM)

static NO int firstTime(unsigned int from)
{
    unsigned int slot;

    for (slot = from / 4 % 8192; seen[slot]; slot = (slot + 1) % 8192) {
        if (seen[slot] == from) {
            return 0;
        }
    }
    seen[slot] = from;
    return 1;
}

/* a null pointer in use; the program stops right after */
static NO void null(unsigned int a, unsigned int size, unsigned int from, const char *what)
{
    char s[160];

    if (a + FROM < 0x10000 && firstTime(from)) {
        write(1, s, sprintf(s, "NULL %x %s %d at %x\n", from, what, size, a + FROM));
    }
}

static NO void load(unsigned int a, unsigned int size, unsigned int from)
{
    unsigned int by, i;
    unsigned char *p = (unsigned char *)(unsigned long)(a + FROM);
    char s[160];

    null(a, size, from, "reads");
    copyFrom = a, copySize = size;
    if (size == 2 && a < SIZE - 16 && !last[a]) { /* "flag |= 1" shows up as a load only */
        last[a] = last[a + 1] = 2;
    }
    if (a >= SIZE - 16 || !(by = last[a]) || by == size || (by >= 4 && size >= 4)) {
        return;
    }
    /* the same in both orders? then nobody notices */
    for (i = 1; i < (size > by ? size : 4); i++) {
        if (p[i] != p[0]) {
            break;
        }
    }
    if (i == (size > by ? size : 4)) {
        return;
    }
    if (!firstTime(from)) {
        return;
    }
    write(1, s, sprintf(s, "WIDTH %x reads %d of %d at %x: %02x%02x%02x%02x\n", from, size, by, a + FROM, p[0], p[1], p[2],
                        p[3]));
}

static NO void copy(unsigned int to, unsigned int from, unsigned long n)
{
    if (to < SIZE && from < SIZE && to + n < SIZE && from + n < SIZE) {
        __real_memcpy(last + to, last + from, n);
    } else if (to < SIZE && to + n < SIZE) {
        __real_memset(last + to, 0, n);
    }
}

static NO void store(unsigned int a, unsigned int size, unsigned int from)
{
    unsigned int i;

    null(a, size, from, "writes");
    if (size >= 8 && copySize == size) { /* probably a structure's part being copied */
        copy(a, copyFrom, size);
    } else if (a < SIZE - 16) {
        for (i = 0; i < size; i++) {
            last[a + i] = size;
        }
    }
}

#define HERE ((unsigned int)(unsigned long)__builtin_return_address(0) - 4)
#define EACH(n)                                                                                                           \
    NO void __asan_load##n##_noabort(void *p) { load(AT(p), n, HERE); }                                                   \
    NO void __asan_store##n##_noabort(void *p) { store(AT(p), n, HERE); }
EACH(1) EACH(2) EACH(4) EACH(8) EACH(16)

NO void __asan_loadN_noabort(void *p, long n) { copyFrom = AT(p), copySize = n; }
NO void __asan_storeN_noabort(void *p, long n)
{
    copy(AT(p), copySize == n ? copyFrom : SIZE, n);
}
/* src/swap.c says what it made of a file */
NO void widthMark(void *p, int n, int size)
{
    if (AT(p) < SIZE && n > 0) {
        __real_memset(last + AT(p), size, n);
    }
}
NO void __asan_handle_no_return(void) {}

NO void *__wrap_memcpy(void *to, const void *from, unsigned long n)
{
    copy(AT(to), AT(from), n);
    return __real_memcpy(to, from, n);
}

NO void *__wrap_memset(void *to, int c, unsigned long n)
{
    copy(AT(to), SIZE, n);
    return __real_memset(to, c, n);
}
