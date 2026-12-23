/* What the system needs to know to start the program. RPCS3 does without; not tried on the console. */
static const unsigned int param[8] __attribute__((section(".sys_proc_param"), aligned(8), used)) = {
    32,         /* bytes */
    0x13bcc5f6, /* what marks it */
    0x9000,     /* its version */
    0x192001,   /* the oldest system software */
    1001,       /* the main thread's priority */
    0x100000,   /* its stack */
    0x100000,   /* memory pages of 1 MB */
    0,
};

/* The C library's heap, for thread stacks and sound memory: the PS3's own would lie outside the game's 128 MB (see the
   memory map in the Makefile). */
static char heap[16 << 20] __attribute__((aligned(65536)));

/* in place of librt's: an address, or -1 when it is full (as a number, for our pointers have 4 bytes) */
long __librt_sbrk_r(void *reent, long bytes)
{
    static long used;

    if (used + bytes > (long)sizeof heap) {
        return -1;
    }
    used += bytes;
    return (long)(unsigned long)heap + used - bytes;
}
