/* The PS2 C library's random numbers (sce/libc/stdlib/rand.c, same sequence): 31 bits, starting from 1.
 * The PS3 library's rand gives other numbers. */
static unsigned int next = 1;

void srand(int seed)
{
    next = seed;
}

int rand(void)
{
    next = next * 0x41C64E6D + 0x3039;
    return next & 0x7fffffff;
}

/* the PS2 compiler's helpers for its software doubles */
float dptofp(double v)
{
    return (float)v;
}

double fptodp(float v)
{
    return v;
}
