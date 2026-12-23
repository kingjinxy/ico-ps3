/*
 * The PS3 version of ico2/seki/src/Matrix.c (PAL): its VU0 code as plain C.
 *
 * Every sum keeps the PS2's order of operations, and the thread must round toward zero, so results match bit for bit.
 * On the PS2 these functions share the VU0 registers. What outlives a call is kept here: the current matrix (vf4-vf7),
 * the stack (VU0 memory and vi15) and the random number (R). Leftovers in the other registers are not kept.
 *
 * Known differences: very small results are not flushed to zero; overflow stops at the largest IEEE float, where the
 * PS2 goes one exponent higher; a zero can have the other sign in the _Rot, _Scale and light matrices; _InversMatrix
 * and the sceVu0 functions leave the current matrix alone (on the PS2 they overwrite it).
 * Not here, because nothing in the PAL executable calls them: _GetRandomVector, _GetRandomVector0,
 * _RotTransCurrentMatrix, _RemakeNormal (which also scales by a register it never sets).
 *
 * Values go through local floats, all inputs read before the first store: dst may be a source, and reading back
 * bytes just stored stalls the PPU.
 */
#include "typedef.h"
#include "tableSin.h"
#include "debug_exception.h"
#include <assert.h>
#include "Matrix.h"

#define VU0_MAX 3.40282347e+38f /* what a division by zero gives */

typedef struct { float x, y, z, w; } Vec;
typedef struct { Vec r[4]; } Mtx;

static Mtx cur;            /* vf4-vf7 */
static Vec stack[256];     /* VU0 data memory, 4 KB */
static unsigned char sp;   /* vi15; the memory wraps at 256 */
static unsigned int rnd = 0x3F800000;
static int vu0PushDepth;

static const Vec unitW = {0.0f, 0.0f, 0.0f, 1.0f};

static inline Vec load(const void *p)
{
    const float *f = p;
    Vec v;
    v.x = f[0], v.y = f[1], v.z = f[2], v.w = f[3];
    return v;
}

static inline void store(void *p, Vec v)
{
    float *f = p;
    f[0] = v.x, f[1] = v.y, f[2] = v.z, f[3] = v.w;
}

static inline Mtx loadM(const void *p)
{
    const float *f = p;
    Mtx m;
    m.r[0] = load(f), m.r[1] = load(f + 4), m.r[2] = load(f + 8), m.r[3] = load(f + 12);
    return m;
}

static inline void storeM(void *p, Mtx m)
{
    float *f = p;
    store(f, m.r[0]), store(f + 4, m.r[1]), store(f + 8, m.r[2]), store(f + 12, m.r[3]);
}

static inline Vec vec(float x, float y, float z, float w)
{
    Vec v;
    v.x = x, v.y = y, v.z = z, v.w = w;
    return v;
}

static inline Vec apply(Mtx m, Vec v)
{
    return vec(m.r[0].x * v.x + m.r[1].x * v.y + m.r[2].x * v.z + m.r[3].x * v.w,
               m.r[0].y * v.x + m.r[1].y * v.y + m.r[2].y * v.z + m.r[3].y * v.w,
               m.r[0].z * v.x + m.r[1].z * v.y + m.r[2].z * v.z + m.r[3].z * v.w,
               m.r[0].w * v.x + m.r[1].w * v.y + m.r[2].w * v.z + m.r[3].w * v.w);
}

static inline Mtx mul(Mtx a, Mtx b)
{
    Mtx m;
    m.r[0] = apply(a, b.r[0]), m.r[1] = apply(a, b.r[1]), m.r[2] = apply(a, b.r[2]), m.r[3] = apply(a, b.r[3]);
    return m;
}

static inline Mtx transpose(Mtx m)
{
    Mtx t;
    t.r[0] = vec(m.r[0].x, m.r[1].x, m.r[2].x, m.r[3].x);
    t.r[1] = vec(m.r[0].y, m.r[1].y, m.r[2].y, m.r[3].y);
    t.r[2] = vec(m.r[0].z, m.r[1].z, m.r[2].z, m.r[3].z);
    t.r[3] = vec(m.r[0].w, m.r[1].w, m.r[2].w, m.r[3].w);
    return t;
}

static inline Mtx unitMatrix(void)
{
    Mtx m;
    m.r[0] = vec(1.0f, 0.0f, 0.0f, 0.0f), m.r[1] = vec(0.0f, 1.0f, 0.0f, 0.0f);
    m.r[2] = vec(0.0f, 0.0f, 1.0f, 0.0f), m.r[3] = unitW;
    return m;
}

/* a * s + b * t */
static inline Vec blend(Vec a, float s, Vec b, float t)
{
    return vec(a.x * s + b.x * t, a.y * s + b.y * t, a.z * s + b.z * t, a.w * s + b.w * t);
}

static inline Vec scale3(Vec v, float s)
{
    return vec(v.x * s, v.y * s, v.z * s, v.w);
}

static inline Vec sub(Vec a, Vec b)
{
    return vec(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w);
}

static inline Vec cross(Vec a, Vec b)
{
    return vec(a.y * b.z - b.y * a.z, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y, 0.0f);
}

static inline float vuSqrt(float x)
{
    return __builtin_sqrtf(__builtin_fabsf(x));
}

/* 1 / sqrt(x); like the VU, the largest float for zero (a very small x counts as zero) */
static inline float vuInvSqrt(float x)
{
    x = __builtin_fabsf(x);
    return x < 1.17549435e-38f ? VU0_MAX : 1.0f / __builtin_sqrtf(x);
}

void _InitCurrentMatrix(void)
{
    cur = unitMatrix();
    sp = 0;
}

void _UnitCurrentMatrix(void)
{
    cur = unitMatrix();
    sp = 0;
}

void _PushCurrentMatrix(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        stack[sp++] = cur.r[i];
    }
}

void _PopCurrentMatrix(void)
{
    int i;
    for (i = 3; i >= 0; i--) {
        cur.r[i] = stack[--sp];
    }
}

void _TransCurrentMatrix(void *v)
{
    cur.r[3] = apply(cur, load(v));
}

void _SetTransCurrentMatrix(void *v)
{
    cur.r[3] = load(v);
}

void _ClearTransCurrentMatrix(void)
{
    cur.r[3] = unitW;
}

void _RotCurrentMatrixX(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    Vec y = cur.r[1], z = cur.r[2];
    cur.r[1] = blend(y, c, z, s);
    cur.r[2] = blend(y, -s, z, c);
}

void _RotCurrentMatrixY(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    Vec x = cur.r[0], z = cur.r[2];
    cur.r[0] = blend(x, c, z, -s);
    cur.r[2] = blend(x, s, z, c);
}

void _RotCurrentMatrixZ(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    Vec x = cur.r[0], y = cur.r[1];
    cur.r[0] = blend(x, c, y, s);
    cur.r[1] = blend(x, -s, y, c);
}

static inline Vec scale4(Vec v, float s)
{
    return vec(v.x * s, v.y * s, v.z * s, v.w * s);
}

void _ScaleCurrentMatrix(float sx, float sy, float sz)
{
    cur.r[0] = scale4(cur.r[0], sx);
    cur.r[1] = scale4(cur.r[1], sy);
    cur.r[2] = scale4(cur.r[2], sz);
}

void _GetCurrentMatrix(void *dst)
{
    storeM(dst, cur);
}

void _GetCurrentMatrixTrans(void *dst)
{
    store(dst, cur.r[3]);
}

void _SetCurrentMatrix(void *m)
{
    cur = loadM(m);
}

void _MulCurrentMatrixR(void *m)
{
    cur = mul(cur, loadM(m));
}

void _MulCurrentMatrixL(void *m)
{
    cur = mul(loadM(m), cur);
}

void _ApplyCurrentMatrix(void *dst, void *src)
{
    store(dst, apply(cur, load(src)));
}

void _RotTransPersCurrentMatrix(void *dst, void *src)
{
    Vec v = apply(cur, load(src));
    float q = __builtin_fabsf(v.w) < 1.17549435e-38f ? __builtin_copysignf(VU0_MAX, v.w) : 1.0f / v.w;
    store(dst, scale3(v, q));
}

void _TransposeCurrentMatrix(void)
{
    cur = transpose(cur);
}

void _TransposeRotationCurrentMatrix(void)
{
    Mtx t = transpose(cur);
    t.r[0].w = cur.r[0].w, t.r[1].w = cur.r[1].w, t.r[2].w = cur.r[2].w;
    t.r[3] = cur.r[3];
    cur = t;
}

void _InverseCurrentMatrix(void)
{
    Vec t = scale3(cur.r[3], -1.0f);
    t.w = 1.0f;
    _TransposeRotationCurrentMatrix();
    cur.r[3] = unitW;
    cur.r[3] = apply(cur, t);
}

/* vf1-vf31 on the PS2. The slots of the registers not kept here stay as they are. */
void _PushVu0Registers(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        stack[(unsigned char)(sp + 3 + i)] = cur.r[i];
    }
    sp += 31;

    if (++vu0PushDepth >= 6) {
        debug_assert("src/Matrix.c", 1063);
        __assert("src/Matrix.c", 1063, "0");
    }
}

void _PopVu0Registers(void)
{
    int i;
    sp -= 31;
    for (i = 0; i < 4; i++) {
        cur.r[i] = stack[(unsigned char)(sp + 3 + i)];
    }

    if (--vu0PushDepth < 0) {
        debug_assert("src/Matrix.c", 1119);
        __assert("src/Matrix.c", 1119, "0");
    }
}

void _NormalizeVector(void *dst, void *src)
{
    Vec v = load(src);
    store(dst, scale3(v, vuInvSqrt(v.x * v.x + v.y * v.y + v.z * v.z)));
}

float _InnerProduct(void *a, void *b)
{
    Vec v = load(a), u = load(b);
    return v.x * u.x + v.y * u.y + v.z * u.z;
}

void _OuterProduct(void *dst, void *a, void *b)
{
    store(dst, cross(load(a), load(b)));
}

void _AddVector(void *dst, void *a, void *b)
{
    Vec v = load(a), u = load(b);
    store(dst, vec(v.x + u.x, v.y + u.y, v.z + u.z, v.w + u.w));
}

void _AddVectorXYZ(void *dst, void *a, void *b)
{
    Vec v = load(a), u = load(b);
    store(dst, vec(v.x + u.x, v.y + u.y, v.z + u.z, v.w));
}

void _SubVector(void *dst, void *a, void *b)
{
    store(dst, sub(load(a), load(b)));
}

void _SubVectorXYZ(void *dst, void *a, void *b)
{
    Vec v = load(a), u = load(b);
    store(dst, vec(v.x - u.x, v.y - u.y, v.z - u.z, v.w));
}

void _ScaleVector(void *dst, void *src, float s)
{
    store(dst, scale4(load(src), s));
}

void _ScaleVectorXYZ(void *dst, void *src, float s)
{
    store(dst, scale3(load(src), s));
}

void _ScaleVector2XYZ(void *dst, void *a, void *b)
{
    Vec v = load(a), u = load(b);
    store(dst, vec(v.x * u.x, v.y * u.y, v.z * u.z, v.w));
}

/* the PPU's conversion truncates and saturates, as the VU's does */
void _FTOI4Vector(void *dst, void *src)
{
    Vec v = load(src);
    int *d = dst;
    d[0] = (int)(v.x * 16.0f), d[1] = (int)(v.y * 16.0f), d[2] = (int)(v.z * 16.0f), d[3] = (int)(v.w * 16.0f);
}

void _FTOI0Vector(void *dst, void *src)
{
    Vec v = load(src);
    int *d = dst;
    d[0] = (int)v.x, d[1] = (int)v.y, d[2] = (int)v.z, d[3] = (int)v.w;
}

void _CopyVector(void *dst, void *src)
{
    store(dst, load(src));
}

void _CopyIVector(void *dst, void *src)
{
    store(dst, load(src));
}

void _UnitVector(void *dst)
{
    store(dst, unitW);
}

void _InterVector(void *dst, void *a, void *b, float t)
{
    store(dst, blend(load(a), t, load(b), 1.0f - t));
}

void _InterVectorXYZ(void *dst, void *a, void *b, float t)
{
    Vec v = load(a), r = blend(v, t, load(b), 1.0f - t);
    r.w = v.w;
    store(dst, r);
}

static inline float length(Vec v)
{
    return vuSqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

float _GetNorm(void *v)
{
    return length(load(v));
}

float _GetLength(void *a, void *b)
{
    return length(sub(load(a), load(b)));
}

float _GetLengthXY(void *a, void *b)
{
    Vec v = sub(load(a), load(b));
    return vuSqrt(v.x * v.x + v.y * v.y);
}

float _GetLengthXZ(void *a, void *b)
{
    Vec v = sub(load(a), load(b));
    return vuSqrt(v.x * v.x + v.z * v.z);
}

void _CopyMatrix(void *dst, const void *src)
{
    storeM(dst, loadM(src));
}

void _MulMatrix(void *dst, void *a, void *b)
{
    storeM(dst, mul(loadM(a), loadM(b)));
}

void _ApplyMatrix(void *dst, void *m, void *v)
{
    store(dst, apply(loadM(m), load(v)));
}

void _UnitMatrix(void *dst)
{
    storeM(dst, unitMatrix());
}

void _UnitRotation(void *dst)
{
    Mtx m = unitMatrix();
    float *d = dst;
    store(d, m.r[0]), store(d + 4, m.r[1]), store(d + 8, m.r[2]);
}

void _ScaleMatrixV(void *dst, void *src, void *v)
{
    Vec s = load(v);
    Mtx m = unitMatrix();
    m.r[0].x = s.x, m.r[1].y = s.y, m.r[2].z = s.z;
    storeM(dst, mul(loadM(src), m));
}

void _TransposeMatrix(void *dst, void *src)
{
    storeM(dst, transpose(loadM(src)));
}

void _InversMatrix(void *dst, void *src)
{
    Mtx m = loadM(src);
    Vec t = m.r[3], r;
    m.r[3] = vec(0.0f, 0.0f, 0.0f, t.w);
    m = transpose(m);
    r = apply(m, vec(t.x, t.y, t.z, 0.0f));
    m.r[3] = vec(0.0f - r.x, 0.0f - r.y, 0.0f - r.z, t.w);
    storeM(dst, m);
}

void _SetCameraMatrix(void *dst, void *pos, void *dir, void *up)
{
    float m[4][4];
    float t[4];

    _UnitMatrix(m);
    _OuterProduct(t, up, dir);
    _NormalizeVector(m[0], t);
    _NormalizeVector(m[2], dir);
    _OuterProduct(m[1], m[2], m[0]);
    _CopyVector(m[3], pos);
    _InversMatrix(dst, m);
}

float _Sqrt(float x)
{
    return vuSqrt(x);
}

static inline Vec negNormal(Vec v)
{
    v = scale3(v, -1.0f);
    return scale3(v, vuInvSqrt(v.x * v.x + v.y * v.y + v.z * v.z));
}

void _MakeNormalLightMatrix(void *dst, void *s0, void *s1, void *s2)
{
    Mtx m;
    m.r[0] = negNormal(load(s0)), m.r[1] = negNormal(load(s1)), m.r[2] = negNormal(load(s2));
    m.r[3] = unitW;
    storeM(dst, transpose(m));
}

void _MakeLightColorMatrix(void *dst, void *s0, void *s1, void *s2, void *s3)
{
    Mtx m;
    m.r[0] = load(s0), m.r[1] = load(s1), m.r[2] = load(s2), m.r[3] = load(s3);
    storeM(dst, m);
}

/* the VU's random number is a float from 1 to 2 whose low 23 bits are a shift register */
void _InitRandom(float seed)
{
    IntFloat a, b;
    a.f = seed + 1.0f;
    b.f = seed + seed;
    rnd = 0x3F800000 | ((a.i ^ b.i) & 0x7FFFFF);
}

float _GetRandom(void)
{
    IntFloat r;
    rnd = 0x3F800000 | (((rnd << 1) ^ ((rnd >> 4 ^ rnd >> 22) & 1)) & 0x7FFFFF);
    r.i = rnd;
    return r.f - 1.0f;
}
