/* C versions of the VU0 assembly inside the game's files (ps3/src/vu0game.c). No short names: game files include this. */
#ifndef PS3_VU0GAME_H
#define PS3_VU0GAME_H

/* "current matrix" is Matrix.c's; "point" means that w counts as 1 */
void vu0ApplyPoint(void *dst, const void *m, const void *p);
void vu0ApplyDirection(void *dst, const void *m, const void *v); /* rotation part only, w too */
void vu0ApplyCurrentPoint(void *dst, const void *p);
void vu0AddWeightedPoint(void *dst, const void *p, float weight); /* xyz of dst += current matrix * p * weight */
void vu0RotTransYXZ(const void *t, float cx, float sx, float cy, float sy, float cz, float sz); /* on the current matrix */

/* The clipping flag register: 6 bits a point (+x -x +y -y +z -z), the newest lowest, the last four points. */
int vu0Clip(const void *p);                      /* against its own w */
int vu0ClipCurrentPoint(const void *p);          /* transformed, against its w */
int vu0ClipCurrentPointAt(const void *p, float w);

/* transformed by the current matrix and divided by w */
void vu0ProjectXYZW(void *dst, const void *p);
int vu0ProjectZ(const void *p);                                            /* as an int */
void vu0ProjectI4(volatile int *dst, const void *p);                       /* xyz, 4 bits of fraction */
void vu0ProjectClampI4(void *dst, const void *p, float lo, float hi);      /* xy held to lo..hi; w undivided */

/* the point between a and b where x, y or z is the given value; the other words of dst as noted */
void vu0CutX(float *dst, const float *a, const float *b, float x);
void vu0CutY(float *dst, const float *a, const float *b, float y);
void vu0CutNear(float *a, const float *b); /* moves a to z = 1 */

float vu0LengthSquare(const void *v);
float vu0LengthSquareXZ(const void *v);
float vu0InvSqrt(float x);
float vu0InvLengthXZ(const void *v);
float vu0SubInvLength(void *dst, const void *a, const void *b); /* dst = a - b; 1 / length */
void vu0AddScaledXYZ(void *dst, const void *a, const void *b, float s); /* a + b * s, w of a */
void vu0ScaleXZ(void *dst, const void *v, float s);

float vu0QuatDot(const void *a, const void *b);
void vu0QuatMul(void *dst, const void *a, const void *b);
void vu0QuatToRotation(void *dst, const void *q); /* three rows */

/* lightning.c's chains of math library calls, each as one function that keeps its numbers in registers. They return 0 (the last one -1), with
 * nothing stored, when a number is tiny: then the calls themselves must do it. */
int vu0LightningStart(const char *matrices, const void *m, int segments); /* 0: tiny numbers in the matrices, use none of these */
int vu0LightningFrame(void *dir, void *a, void *b, const void *m, float x, float y);
int vu0LightningPoint(void *q, const void *m, float x, float y, float f, const void *a, float sa, const void *b, float sb);
float vu0LightningSide(void *out, void *prev, void *delta, const void *q, const void *cur, int first, const void *m); /* delta's length */
int vu0LightningEnds(void *pt, int *flags, const char *matrices, const void *pos, const void *dir, float half);
int vu0LightningScreen(void *xyz, void *st, const void *pt, float s, float t, float q);

void vu0SetRandom(float seed); /* the random number register, from the bits of seed */

/* Shadow.c's strip of six projected vertices, which the VU0 registers hold from edge to edge */
void vu0VolumeStart(const void *m, const void *dir);
float vu0VolumeEdge(const void *a, const void *b, const void *origin, void *oa, void *ob);
void vu0VolumeSlide(int end, float t, const void *origin);
float vu0VolumeFaceZ(int a, int b, int c); /* PS2 register numbers, 20 to 25 */
void vu0VolumeVerts(void *dst);

#endif
