/*
 * PS2 vector and matrix helpers in plain C, for the files that replace VU0 assembly.
 *
 * Every sum keeps the PS2's order of operations, and the thread must round toward zero, so results match bit for bit.
 * Load every input before the first store: dst may be a source, and reading back bytes just stored stalls the PPU.
 */
#ifndef PS3_VU0_H
#define PS3_VU0_H

/* What a division by zero gives: the VU's largest number, 0x7FFFFFFF. A float cannot hold it here, so factors that come
   from a division are doubles; the product with a float is exact and is then rounded once, as on the VU. A product too
   large for a float becomes the largest float. */
#define VU0_MAX 6.8056469327705772e+38

typedef struct { float x, y, z, w; } Vec;
typedef struct { Vec r[4]; } Mtx;

extern Mtx vu0Current; /* the current matrix, vf4 to vf7; in Matrix.c */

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

/*
 * The VU reads numbers below 2^-126 as 0 and turns such results into 0. The PPU keeps them and has no mode for it, so M, A
 * and S (multiply, add, subtract) do that when z is set. It is slow, so functions check their inputs once (tiny): when
 * every nonzero input is at least 2^-50, no product or sum here gets below 2^-126, and plain arithmetic gives the same.
 *
 * The VU has no infinity and no "not a number" either: those bits are large numbers there, and 0 times one is 0. The game
 * leaves w unset in many vectors, so leftovers from the stack get here. z also reads them as the largest float.
 */
#define INLINE static inline __attribute__((always_inline))
#define TINY 0x26800000        /* 2^-50 */
#define TINY_LENGTH 0x31800000 /* 2^-28, for squares of differences */

/* runs the statement with z = 0 or 1, as constants */
#define VU0(tiny, ...)                    \
    do {                                  \
        if (__builtin_expect((tiny), 0)) { \
            enum { z = 1 };               \
            __VA_ARGS__;                  \
        } else {                          \
            enum { z = 0 };               \
            __VA_ARGS__;                  \
        }                                 \
    } while (0)

/* Is any of n floats nonzero and below the limit, or infinite or not a number? Two at a time as integers; the top bit of each half is the answer. */
INLINE int tinyBelow(const void *p, int n, unsigned int limit)
{
    const unsigned long long *q = p, ones = 0x100000001ULL;
    unsigned long long bad = 0, m;
    int i;
#pragma GCC unroll 8
    for (i = 0; i < n / 2; i++) {
        m = q[i] & 0x7FFFFFFF * ones;
        bad |= ((m + 0x7FFFFFFF * ones) & ~(m + (0x80000000U - limit) * ones)) | (m + 0x00800000 * ones);
    }
    return (bad & 0x80000000U * ones) != 0;
}

INLINE int tinyVec(const void *p)
{
    return tinyBelow(p, 4, TINY);
}

INLINE int tinyMtx(const void *p)
{
    return tinyBelow(p, 16, TINY);
}

/* a difference can be much smaller than the numbers it comes from, hence the higher limit */
INLINE int tinyDiff(const void *a, const void *b)
{
    return tinyBelow(a, 4, TINY_LENGTH) | tinyBelow(b, 4, TINY_LENGTH);
}

INLINE int tinyFloat(float x)
{
    return (__builtin_fabsf(x) < 8.8817842e-16f && x != 0.0f) || !(__builtin_fabsf(x) <= __FLT_MAX__);
}

INLINE float flush(float x)
{
    return __builtin_fabsf(x) < 1.17549435e-38f ? x * 0.0f : __builtin_fabsf(x) <= __FLT_MAX__ ? x : __builtin_copysignf(__FLT_MAX__, x);
}

INLINE float M(float a, float b, int z)
{
    return z ? flush(flush(a) * flush(b)) : a * b;
}

INLINE float A(float a, float b, int z)
{
    return z ? flush(flush(a) + flush(b)) : a + b;
}

INLINE float S(float a, float b, int z)
{
    return z ? flush(flush(a) - flush(b)) : a - b;
}

/* a * b + c * d + e * f + g * h, from left to right */
INLINE float dot4(float a, float b, float c, float d, float e, float f, float g, float h, int z)
{
    return A(A(A(M(a, b, z), M(c, d, z), z), M(e, f, z), z), M(g, h, z), z);
}

INLINE Vec applyWith(Mtx m, Vec v, int z)
{
    return vec(dot4(m.r[0].x, v.x, m.r[1].x, v.y, m.r[2].x, v.z, m.r[3].x, v.w, z),
               dot4(m.r[0].y, v.x, m.r[1].y, v.y, m.r[2].y, v.z, m.r[3].y, v.w, z),
               dot4(m.r[0].z, v.x, m.r[1].z, v.y, m.r[2].z, v.z, m.r[3].z, v.w, z),
               dot4(m.r[0].w, v.x, m.r[1].w, v.y, m.r[2].w, v.z, m.r[3].w, v.w, z));
}

/* one copy per file: it is large and rarely runs */
static __attribute__((noinline, cold, unused)) void applyTiny(Vec *dst, const Mtx *m, const Vec *v)
{
    *dst = applyWith(*m, *v, 1);
}

INLINE Vec apply(Mtx m, Vec v, int z)
{
    if (z) {
        /* copies, so that the usual path keeps everything in registers */
        Mtx a = m;
        Vec b = v, r;
        applyTiny(&r, &a, &b);
        return vec(r.x, r.y, r.z, r.w);
    }
    return applyWith(m, v, 0);
}

INLINE Mtx mul(Mtx a, Mtx b, int z)
{
    Mtx m;
    m.r[0] = apply(a, b.r[0], z), m.r[1] = apply(a, b.r[1], z);
    m.r[2] = apply(a, b.r[2], z), m.r[3] = apply(a, b.r[3], z);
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

/* The VU0 code transposes by adding 0 to all but the diagonal, which turns -0 into 0. */
INLINE Mtx transposeAdd(Mtx m, int z)
{
    Mtx t;
    t.r[0] = vec(m.r[0].x, A(0.0f, m.r[1].x, z), A(0.0f, m.r[2].x, z), A(0.0f, m.r[3].x, z));
    t.r[1] = vec(A(0.0f, m.r[0].y, z), m.r[1].y, A(0.0f, m.r[2].y, z), A(0.0f, m.r[3].y, z));
    t.r[2] = vec(A(0.0f, m.r[0].z, z), A(0.0f, m.r[1].z, z), m.r[2].z, A(0.0f, m.r[3].z, z));
    t.r[3] = vec(A(0.0f, m.r[0].w, z), A(0.0f, m.r[1].w, z), A(0.0f, m.r[2].w, z), m.r[3].w);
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
INLINE Vec blend(Vec a, float s, Vec b, float t, int z)
{
    return vec(A(M(a.x, s, z), M(b.x, t, z), z), A(M(a.y, s, z), M(b.y, t, z), z), A(M(a.z, s, z), M(b.z, t, z), z),
               A(M(a.w, s, z), M(b.w, t, z), z));
}

INLINE Vec scale3(Vec v, float s, int z)
{
    return vec(M(v.x, s, z), M(v.y, s, z), M(v.z, s, z), v.w);
}

INLINE Vec scale4(Vec v, float s, int z)
{
    return vec(M(v.x, s, z), M(v.y, s, z), M(v.z, s, z), M(v.w, s, z));
}

/* a number times a factor from a division */
INLINE float mulq(float x, double q, int z)
{
    return z ? flush((float)(flush(x) * q)) : (float)(x * q);
}

INLINE Vec scale3q(Vec v, double q, int z)
{
    return vec(mulq(v.x, q, z), mulq(v.y, q, z), mulq(v.z, q, z), v.w);
}

INLINE Vec add(Vec a, Vec b, int z)
{
    return vec(A(a.x, b.x, z), A(a.y, b.y, z), A(a.z, b.z, z), A(a.w, b.w, z));
}

INLINE Vec sub(Vec a, Vec b, int z)
{
    return vec(S(a.x, b.x, z), S(a.y, b.y, z), S(a.z, b.z, z), S(a.w, b.w, z));
}

INLINE Vec cross(Vec a, Vec b, int z)
{
    return vec(S(M(a.y, b.z, z), M(b.y, a.z, z), z), S(M(a.z, b.x, z), M(b.z, a.x, z), z),
               S(M(a.x, b.y, z), M(b.x, a.y, z), z), 0.0f);
}

INLINE float dot3(Vec a, Vec b, int z)
{
    return A(A(M(a.x, b.x, z), M(a.y, b.y, z), z), M(a.z, b.z, z), z);
}

static inline float vuSqrt(float x)
{
    return __builtin_sqrtf(flush(__builtin_fabsf(x)));
}

/* 1 / sqrt(x) */
static inline double vuInvSqrt(float x)
{
    x = __builtin_fabsf(x);
    return x < 1.17549435e-38f ? VU0_MAX : 1.0f / __builtin_sqrtf(x);
}

/* 1 / x */
static inline double vuInv(float x)
{
    return __builtin_fabsf(x) < 1.17549435e-38f ? __builtin_copysign(VU0_MAX, x) : flush(1.0f / x);
}

/* Rotations as whole matrices: the VU0 code multiplies by the zeros too, and that decides the sign of a zero result.
   Sines and cosines are never tiny. */
static inline Mtx rotX(float c, float s)
{
    Mtx m = unitMatrix();
    m.r[1] = vec(0.0f, 0.0f + c, 0.0f + s, 0.0f), m.r[2] = vec(0.0f, 0.0f - s, 0.0f + c, 0.0f);
    return m;
}

static inline Mtx rotY(float c, float s)
{
    Mtx m = unitMatrix();
    m.r[0] = vec(0.0f + c, 0.0f, 0.0f - s, 0.0f), m.r[2] = vec(0.0f + s, 0.0f, 0.0f + c, 0.0f);
    return m;
}

static inline Mtx rotZ(float c, float s)
{
    Mtx m = unitMatrix();
    m.r[0] = vec(0.0f + c, 0.0f + s, 0.0f, 0.0f), m.r[1] = vec(0.0f - s, 0.0f + c, 0.0f, 0.0f);
    return m;
}

/* the inverse of a rotation and translation */
INLINE Mtx inverse(Mtx m, int z)
{
    Vec t = m.r[3], r;
    m.r[3] = vec(0.0f, 0.0f, 0.0f, t.w);
    m = transpose(m);
    r = apply(m, vec(t.x, t.y, t.z, 0.0f), z);
    m.r[3] = vec(S(0.0f, r.x, z), S(0.0f, r.y, z), S(0.0f, r.z, z), t.w);
    return m;
}

#endif
