/* the game's little-endian files, turned around in memory (ps3/src/swap.c) */
void swapFile(char *name, void *p, int size);
void swapTexture(void *p);
void swapStreamMotion(void *p, int size);
