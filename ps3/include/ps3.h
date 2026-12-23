/* included before every file: functions some game files call without declaring them */
#include <string.h>
#include <stdlib.h>
#include <eekernel.h>
int abs(int x);
void LoadExecPS2();

/* a 4-byte number read from the disc */
#define LE32(x) ((x) = __builtin_bswap32(x))
/* a structure or union whose parts overlap by the PS2's byte order: the compiler swaps at every access */
#define LITTLE __attribute__((scalar_storage_order("little-endian")))

/* src/screen.c */
void screenShrink(int red, int green, int blue);
/* src/gs.c */
void gsForget(unsigned int image);

/* the PS2 has 16 KB of fast memory at a fixed address; the PPU's cache does that job */
extern char scratchpad[16384];
