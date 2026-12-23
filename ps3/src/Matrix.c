/*
 * The PS3 version of ico2/seki/src/Matrix.c (PAL): its VU0 code as plain C.
 *
 * Every sum keeps the PS2's order of operations, and the thread must round toward zero, so results match the
 * recompiled PAL code bit for bit (which can itself be one unit off a real PS2 in a sum, see docs/lessons.md).
 * On the PS2 these functions share the VU0 registers. What outlives a call is kept here: the current matrix (vf4-vf7),
 * the stack (VU0 memory and vi15) and the random number (R). Leftovers in the other registers are not kept.
 *
 * Known differences: a result above the largest IEEE float becomes that float, where the PS2 goes one exponent higher;
 * _InversMatrix and the sceVu0 functions leave the current matrix alone. On the PS2 they overwrite it, but the game never
 * uses it afterwards:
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
#include "vu0game.h"

Mtx vu0Current;
static Vec stack[256];     /* VU0 data memory, 4 KB */
static unsigned char sp;   /* vi15; the memory wraps at 256 */
static unsigned int rnd = 0x3F800000;
static int vu0PushDepth;

void _InitCurrentMatrix(void)
{
    vu0Current = unitMatrix();
    sp = 0;
}

void _UnitCurrentMatrix(void)
{
    vu0Current = unitMatrix();
    sp = 0;
}

void _PushCurrentMatrix(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        stack[sp++] = vu0Current.r[i];
    }
}

void _PopCurrentMatrix(void)
{
    int i;
    for (i = 3; i >= 0; i--) {
        vu0Current.r[i] = stack[--sp];
    }
}

void _TransCurrentMatrix(void *v)
{
    VU0(tinyMtx(&vu0Current) | tinyVec(v), vu0Current.r[3] = apply(vu0Current, load(v), z));
}

void _SetTransCurrentMatrix(void *v)
{
    vu0Current.r[3] = load(v);
}

void _ClearTransCurrentMatrix(void)
{
    vu0Current.r[3] = unitW;
}

void _RotCurrentMatrixX(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    VU0(tinyMtx(&vu0Current), vu0Current = mul(vu0Current, rotX(c, s), z));
}

void _RotCurrentMatrixY(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    VU0(tinyMtx(&vu0Current), vu0Current = mul(vu0Current, rotY(c, s), z));
}

void _RotCurrentMatrixZ(short angle)
{
    float c = GetTableCos(angle), s = GetTableSin(angle);
    VU0(tinyMtx(&vu0Current), vu0Current = mul(vu0Current, rotZ(c, s), z));
}

void _ScaleCurrentMatrix(float sx, float sy, float sz)
{
    Mtx m = unitMatrix();
    m.r[0].x = A(0.0f, sx, 1), m.r[1].y = A(0.0f, sy, 1), m.r[2].z = A(0.0f, sz, 1);
    VU0(tinyMtx(&vu0Current) | tinyFloat(sx) | tinyFloat(sy) | tinyFloat(sz), vu0Current = mul(vu0Current, m, z));
}

void _GetCurrentMatrix(void *dst)
{
    storeM(dst, vu0Current);
}

void _GetCurrentMatrixTrans(void *dst)
{
    store(dst, vu0Current.r[3]);
}

void _SetCurrentMatrix(void *m)
{
    vu0Current = loadM(m);
}

void _MulCurrentMatrixR(void *m)
{
    VU0(tinyMtx(&vu0Current) | tinyMtx(m), vu0Current = mul(vu0Current, loadM(m), z));
}

void _MulCurrentMatrixL(void *m)
{
    VU0(tinyMtx(&vu0Current) | tinyMtx(m), vu0Current = mul(loadM(m), vu0Current, z));
}

void _ApplyCurrentMatrix(void *dst, void *src)
{
    VU0(tinyMtx(&vu0Current) | tinyVec(src), store(dst, apply(vu0Current, load(src), z)));
}

void _RotTransPersCurrentMatrix(void *dst, void *src)
{
    Vec v;
    VU0(tinyMtx(&vu0Current) | tinyVec(src), v = apply(vu0Current, load(src), z));
    store(dst, scale3q(v, vuInv(v.w), 1)); /* a large w can make any result tiny */
}

void _TransposeCurrentMatrix(void)
{
    VU0(tinyMtx(&vu0Current), vu0Current = transposeAdd(vu0Current, z));
}

void _TransposeRotationCurrentMatrix(void)
{
    Mtx t;
    VU0(tinyMtx(&vu0Current), t = transposeAdd(vu0Current, z));
    t.r[0].w = vu0Current.r[0].w, t.r[1].w = vu0Current.r[1].w, t.r[2].w = vu0Current.r[2].w;
    t.r[3] = vu0Current.r[3];
    vu0Current = t;
}

void _InverseCurrentMatrix(void)
{
    int tiny = tinyMtx(&vu0Current);
    Vec t;
    VU0(tiny, t = scale3(vu0Current.r[3], -1.0f, z));
    t.w = 1.0f;
    _TransposeRotationCurrentMatrix();
    vu0Current.r[3] = unitW;
    VU0(tiny, vu0Current.r[3] = apply(vu0Current, t, z));
}

/* vf1-vf31 on the PS2. The slots of the registers not kept here stay as they are. */
void _PushVu0Registers(void)
{
    int i;
    for (i = 0; i < 4; i++) {
        stack[(unsigned char)(sp + 3 + i)] = vu0Current.r[i];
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
        vu0Current.r[i] = stack[(unsigned char)(sp + 3 + i)];
    }

    if (--vu0PushDepth < 0) {
        debug_assert("src/Matrix.c", 1119);
        __assert("src/Matrix.c", 1119, "0");
    }
}

void _NormalizeVector(void *dst, void *src)
{
    Vec v = load(src);
    VU0(tinyVec(src), store(dst, scale3q(v, vuInvSqrt(dot3(v, v, z)), z)));
}

float _InnerProduct(void *a, void *b)
{
    Vec v = load(a), u = load(b);
    VU0(tinyVec(a) | tinyVec(b), return dot4(0.0f, 0.0f, v.x, u.x, v.y, u.y, v.z, u.z, z));
}

void _OuterProduct(void *dst, void *a, void *b)
{
    VU0(tinyVec(a) | tinyVec(b), store(dst, cross(load(a), load(b), z)));
}

void _AddVector(void *dst, void *a, void *b)
{
    VU0(tinyVec(a) | tinyVec(b), store(dst, add(load(a), load(b), z)));
}

void _AddVectorXYZ(void *dst, void *a, void *b)
{
    Vec v = load(a), r;
    VU0(tinyVec(a) | tinyVec(b), r = add(v, load(b), z));
    r.w = v.w;
    store(dst, r);
}

void _SubVector(void *dst, void *a, void *b)
{
    VU0(tinyVec(a) | tinyVec(b), store(dst, sub(load(a), load(b), z)));
}

void _SubVectorXYZ(void *dst, void *a, void *b)
{
    Vec v = load(a), r;
    VU0(tinyVec(a) | tinyVec(b), r = sub(v, load(b), z));
    r.w = v.w;
    store(dst, r);
}

void _ScaleVector(void *dst, void *src, float s)
{
    VU0(tinyVec(src) | tinyFloat(s), store(dst, scale4(load(src), s, z)));
}

void _ScaleVectorXYZ(void *dst, void *src, float s)
{
    VU0(tinyVec(src) | tinyFloat(s), store(dst, scale3(load(src), s, z)));
}

void _ScaleVector2XYZ(void *dst, void *a, void *b)
{
    Vec v = load(a), u = load(b);
    VU0(tinyVec(a) | tinyVec(b), store(dst, vec(M(v.x, u.x, z), M(v.y, u.y, z), M(v.z, u.z, z), v.w)));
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
    VU0(tinyVec(a) | tinyVec(b) | tinyFloat(t), store(dst, blend(load(a), t, load(b), S(1.0f, t, z), z)));
}

void _InterVectorXYZ(void *dst, void *a, void *b, float t)
{
    Vec v = load(a), r;
    VU0(tinyVec(a) | tinyVec(b) | tinyFloat(t), r = blend(v, t, load(b), S(1.0f, t, z), z));
    r.w = v.w;
    store(dst, r);
}

float _GetNorm(void *v)
{
    Vec u = load(v);
    VU0(tinyVec(v), return vuSqrt(dot3(u, u, z)));
}

float _GetLength(void *a, void *b)
{
    Vec v;
    VU0(tinyDiff(a, b), v = sub(load(a), load(b), z); return vuSqrt(dot3(v, v, z)));
}

float _GetLengthXY(void *a, void *b)
{
    Vec v;
    VU0(tinyDiff(a, b), v = sub(load(a), load(b), z); return vuSqrt(A(M(v.x, v.x, z), M(v.y, v.y, z), z)));
}

float _GetLengthXZ(void *a, void *b)
{
    Vec v;
    VU0(tinyDiff(a, b), v = sub(load(a), load(b), z); return vuSqrt(A(M(v.x, v.x, z), M(v.z, v.z, z), z)));
}

void _CopyMatrix(void *dst, const void *src)
{
    storeM(dst, loadM(src));
}

void _MulMatrix(void *dst, void *a, void *b)
{
    VU0(tinyMtx(a) | tinyMtx(b), storeM(dst, mul(loadM(a), loadM(b), z)));
}

void _ApplyMatrix(void *dst, void *m, void *v)
{
    VU0(tinyMtx(m) | tinyVec(v), store(dst, apply(loadM(m), load(v), z)));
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
    VU0(tinyMtx(src) | tinyVec(v), storeM(dst, mul(loadM(src), m, z)));
}

void _TransposeMatrix(void *dst, void *src)
{
    storeM(dst, transpose(loadM(src)));
}

void _InversMatrix(void *dst, void *src)
{
    VU0(tinyMtx(src), storeM(dst, inverse(loadM(src), z)));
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

INLINE Vec negNormal(void *p, int z)
{
    Vec v = scale3(load(p), -1.0f, z);
    return scale3q(v, vuInvSqrt(dot3(v, v, z)), z);
}

void _MakeNormalLightMatrix(void *dst, void *s0, void *s1, void *s2)
{
    Mtx m;
    m.r[3] = unitW;
    VU0(tinyVec(s0) | tinyVec(s1) | tinyVec(s2),
        m.r[0] = negNormal(s0, z), m.r[1] = negNormal(s1, z), m.r[2] = negNormal(s2, z); storeM(dst, transposeAdd(m, z)));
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
    a.f = A(seed, 1.0f, 1);
    b.f = A(seed, seed, 1);
    rnd = 0x3F800000 | ((a.i ^ b.i) & 0x7FFFFF);
}

void vu0SetRandom(float seed)
{
    IntFloat a;
    a.f = seed;
    rnd = 0x3F800000 | (a.i & 0x7FFFFF);
}

float _GetRandom(void)
{
    IntFloat r;
    rnd = 0x3F800000 | (((rnd << 1) ^ ((rnd >> 4 ^ rnd >> 22) & 1)) & 0x7FFFFF);
    r.i = rnd;
    return r.f - 1.0f;
}
