/* The PS2 C library's random numbers (sce/libc/stdlib/rand.c, same sequence): 31 bits, starting from 1.
 * The PS3 library's rand gives other numbers. */
unsigned int randNext = 1;

void srand(int seed)
{
    randNext = seed;
}

int rand(void)
{
    randNext = randNext * 0x41C64E6D + 0x3039;
    return randNext & 0x7fffffff;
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
