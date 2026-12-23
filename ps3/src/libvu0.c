/*
 * The PS3 version of sce/libvu0/libvu0.c, Sony's VU0 math library, as plain C (see vu0.h).
 *
 * Only what the PAL game calls. Unlike the PS2's, these leave the current matrix of Matrix.c alone.
 */
#include <libvu0.h>
#include "vu0.h"

void sceVu0ApplyMatrix(void *dst, void *m, void *v)
{
    VU0(tinyMtx(m) | tinyVec(v), store(dst, apply(loadM(m), load(v), z)));
}

void sceVu0MulMatrix(void *dst, void *m0, void *m1)
{
    VU0(tinyMtx(m0) | tinyMtx(m1), storeM(dst, mul(loadM(m0), loadM(m1), z)));
}

void sceVu0OuterProduct(void *dst, void *a, void *b)
{
    VU0(tinyVec(a) | tinyVec(b), store(dst, cross(load(a), load(b), z)));
}

float sceVu0InnerProduct(void *a, void *b)
{
    VU0(tinyVec(a) | tinyVec(b), return dot3(load(a), load(b), z));
}

/* root and division round separately here, unlike _NormalizeVector's; w becomes 0 */
void sceVu0Normalize(void *dst, void *src)
{
    Vec v = load(src);
    VU0(tinyVec(src), v = scale3q(v, vuInv(vuSqrt(dot3(v, v, z))), z));
    v.w = 0.0f;
    store(dst, v);
}

void sceVu0TransposeMatrix(void *dst, void *src)
{
    storeM(dst, transpose(loadM(src)));
}

void sceVu0InversMatrix(void *dst, void *src)
{
    VU0(tinyMtx(src), storeM(dst, inverse(loadM(src), z)));
}

void sceVu0DivVector(void *dst, void *src, float q)
{
    Vec v = load(src);
    double d = vuInv(q);
    v = scale3q(v, d, 1), v.w = mulq(v.w, d, 1);
    store(dst, v);
}

void sceVu0InterVector(void *dst, void *a, void *b, float t)
{
    VU0(tinyVec(a) | tinyVec(b) | tinyFloat(t), store(dst, blend(load(a), t, load(b), S(1.0f, t, z), z)));
}

void sceVu0InterVectorXYZ(void *dst, void *a, void *b, float t)
{
    Vec v = load(a), r;
    VU0(tinyVec(a) | tinyVec(b) | tinyFloat(t), r = blend(v, t, load(b), S(1.0f, t, z), z));
    r.w = v.w;
    store(dst, r);
}

void sceVu0AddVector(void *dst, void *a, void *b)
{
    VU0(tinyVec(a) | tinyVec(b), store(dst, add(load(a), load(b), z)));
}

void sceVu0SubVector(void *dst, void *a, void *b)
{
    VU0(tinyVec(a) | tinyVec(b), store(dst, sub(load(a), load(b), z)));
}

void sceVu0ScaleVector(void *dst, void *src, float scale)
{
    VU0(tinyVec(src) | tinyFloat(scale), store(dst, scale4(load(src), scale, z)));
}

void sceVu0ScaleVectorXYZ(void *dst, void *src, float scale)
{
    VU0(tinyVec(src) | tinyFloat(scale), store(dst, scale3(load(src), scale, z)));
}

void sceVu0CopyVector(void *dst, void *src)
{
    store(dst, load(src));
}

void sceVu0CopyMatrix(void *dst, void *src)
{
    storeM(dst, loadM(src));
}

/* the PPU's conversion truncates and saturates, as the VU's does */
void sceVu0FTOI4Vector(void *dst, void *src)
{
    Vec v = load(src);
    int *d = dst;
    d[0] = (int)(v.x * 16.0f), d[1] = (int)(v.y * 16.0f), d[2] = (int)(v.z * 16.0f), d[3] = (int)(v.w * 16.0f);
}

void sceVu0FTOI0Vector(void *dst, void *src)
{
    Vec v = load(src);
    int *d = dst;
    d[0] = (int)v.x, d[1] = (int)v.y, d[2] = (int)v.z, d[3] = (int)v.w;
}

void sceVu0ITOF0Vector(void *dst, void *src)
{
    int *s = src;
    store(dst, vec((float)s[0], (float)s[1], (float)s[2], (float)s[3]));
}

void sceVu0UnitMatrix(void *m)
{
    storeM(m, unitMatrix());
}

/* r^n times a constant, multiplied one r^2 at a time */
INLINE float term(float k, float r, float r2, int n, int z)
{
    float t = M(k, r, z);
    for (; n > 1; n -= 2) {
        t = M(t, r2, z);
    }
    return t;
}

INLINE float cosine(float r, int z)
{
    float r2 = M(r, r, z), y;
    y = A(r, term(-0.16666657f, r, r2, 3, z), z);
    y = A(y, term(0.0083330255f, r, r2, 5, z), z);
    y = A(y, term(-0.00019807414f, r, r2, 7, z), z);
    return A(y, term(2.601887e-06f, r, r2, 9, z), z);
}

/* cos and sin of an angle from -pi to pi: the cosine from a polynomial, the sine as the root of 1 - cos * cos */
static inline void cosSin(float a, float *c, float *s)
{
    float r, y, x;
    a = flush(a);
    r = a < 0.0f ? 1.57079637f + a : 1.57079637f - a;
    VU0(__builtin_fabsf(r) < 0.00390625f, y = cosine(r, z)); /* its 9th power would be tiny */
    x = vuSqrt(S(1.0f, M(y, y, 1), 1));
    *c = y;
    *s = a < 0.0f ? 0.0f - x : x;
}

void sceVu0RotMatrixX(void *dst, void *src, float a)
{
    float c, s;
    cosSin(a, &c, &s);
    VU0(tinyMtx(src), storeM(dst, mul(rotX(c, s), loadM(src), z)));
}

void sceVu0RotMatrixY(void *dst, void *src, float a)
{
    float c, s;
    cosSin(a, &c, &s);
    VU0(tinyMtx(src), storeM(dst, mul(rotY(c, s), loadM(src), z)));
}

void sceVu0RotMatrixZ(void *dst, void *src, float a)
{
    float c, s;
    cosSin(a, &c, &s);
    VU0(tinyMtx(src), storeM(dst, mul(rotZ(c, s), loadM(src), z)));
}

/* the VU ranks floats by their bits: -0 below 0, and the smallest numbers are not read as 0 */
static inline int rank(float f)
{
    union { float f; int i; } u;
    u.f = f;
    return u.i < 0 ? ~(u.i & 0x7FFFFFFF) : u.i;
}

static inline float clamp(float x, float min, float max)
{
    x = rank(min) > rank(x) ? min : x;
    return rank(max) < rank(x) ? max : x;
}

void sceVu0ClampVector(void *dst, void *src, float min, float max)
{
    Vec v = load(src);
    store(dst, vec(clamp(v.x, min, max), clamp(v.y, min, max), clamp(v.z, min, max), clamp(v.w, min, max)));
}

/* to screen coordinates with 4 bits of fraction; with mode set, z and w are whole numbers */
void sceVu0RotTransPers(void *dst, void *m, void *src, int mode)
{
    Vec v;
    int *d = dst;
    VU0(tinyMtx(m) | tinyVec(src), v = apply(loadM(m), load(src), z));
    v = scale3q(v, vuInv(v.w), 0); /* tiny numbers become 0 as integers anyway */
    d[0] = (int)(v.x * 16.0f), d[1] = (int)(v.y * 16.0f);
    d[2] = (int)(mode ? v.z : v.z * 16.0f), d[3] = (int)(mode ? v.w : v.w * 16.0f);
}
