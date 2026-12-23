/*
 * The PS3 version of ico2/seki/src/Matrix.c (PAL): its VU0 code as plain C.
 *
 * Every sum keeps the PS2's order of operations, and the thread must round toward zero, so results match the recompiled PAL
 * code bit for bit (which can itself be one unit off a real PS2 in a sum, see docs/lessons.md).
 * On the PS2 these functions share the VU0 registers. What outlives a call is kept here: the current matrix (vf4-vf7),
 * the stack (VU0 memory and vi15) and the random number (R). Leftovers in the other registers are not kept.
 *
 * Known differences: a result above the largest IEEE float becomes that float, where the PS2 goes one exponent higher;
 * very small numbers (below 1.2e-38) are kept, where the PS2 makes them zero (the PPU has no working mode for it); _InversMatrix and the
 * sceVu0 functions leave the current matrix alone. On the PS2 they overwrite it, but the game never uses it afterwards:
 * only a type 12 or 13 node with children in bga_CalcObject could, and no animation on the PAL disc has one.
 * Not here, because nothing in the PAL executable calls them: _GetRandomVector, _GetRandomVector0,
 * _RotTransCurrentMatrix, _RemakeNormal (which also scales by a register it never sets).
 */
#include "typedef.h"
#include "tableSin.h"
#include "debug_exception.h"
#include <assert.h>
#include "Matrix.h"
#include "vu0.h"

static Mtx cur;            /* vf4-vf7 */
static Vec stack[256];     /* VU0 data memory, 4 KB */
static unsigned char sp;   /* vi15; the memory wraps at 256 */
static unsigned int rnd = 0x3F800000;
static int vu0PushDepth;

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
    cur = mul(cur, rotX(c, s));
}

void _RotCurrentMatrixY(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    cur = mul(cur, rotY(c, s));
}

void _RotCurrentMatrixZ(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    cur = mul(cur, rotZ(c, s));
}

void _ScaleCurrentMatrix(float sx, float sy, float sz)
{
    Mtx m = unitMatrix();
    m.r[0].x = 0.0f + sx, m.r[1].y = 0.0f + sy, m.r[2].z = 0.0f + sz;
    cur = mul(cur, m);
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
    store(dst, scale3q(v, vuInv(v.w)));
}

void _TransposeCurrentMatrix(void)
{
    cur = transposeAdd(cur);
}

void _TransposeRotationCurrentMatrix(void)
{
    Mtx t = transposeAdd(cur);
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
    store(dst, scale3q(v, vuInvSqrt(v.x * v.x + v.y * v.y + v.z * v.z)));
}

float _InnerProduct(void *a, void *b)
{
    Vec v = load(a), u = load(b);
    return 0.0f + v.x * u.x + v.y * u.y + v.z * u.z;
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
    storeM(dst, inverse(loadM(src)));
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
    return scale3q(v, vuInvSqrt(v.x * v.x + v.y * v.y + v.z * v.z));
}

void _MakeNormalLightMatrix(void *dst, void *s0, void *s1, void *s2)
{
    Mtx m;
    m.r[0] = negNormal(load(s0)), m.r[1] = negNormal(load(s1)), m.r[2] = negNormal(load(s2));
    m.r[3] = unitW;
    storeM(dst, transposeAdd(m));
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
