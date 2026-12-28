/*
 * How large the RSX draws the game's 512x448 picture. The game and its lists always count in 512x448; only targets of that width grow.
 * BIG (tests/console.sh): 960x720, only to measure its speed. Not finished: effects that read the picture still do so in steps of the PS2's pixels.
 */
#ifdef BIG
enum { PICTURE_W = 960, PICTURE_H = 720, SHOWN_H = 720 };
#else
enum { PICTURE_W = 512, PICTURE_H = 448, SHOWN_H = 224 };
#endif
/* the depth's lines; below them, for a picture larger than the PS2's, the depth at its size, see draw() */
enum { DEPTH_H = (PICTURE_H + 63) & ~63, SMALLER = PICTURE_W != 512 };
#define ACROSS(x, wide) ((wide) == 512 ? (int)(x) * PICTURE_W / 512 : (int)(x)) /* a place in a target with lines this wide */
#define DOWN(y, wide) ((wide) == 512 ? (int)(y) * PICTURE_H / 448 : (int)(y))
