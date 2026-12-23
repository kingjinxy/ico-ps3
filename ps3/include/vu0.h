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

/* The VU0 code transposes by adding 0 to all but the diagonal, which turns -0 into 0. */
static inline Mtx transposeAdd(Mtx m)
{
    Mtx t;
    t.r[0] = vec(m.r[0].x, 0.0f + m.r[1].x, 0.0f + m.r[2].x, 0.0f + m.r[3].x);
    t.r[1] = vec(0.0f + m.r[0].y, m.r[1].y, 0.0f + m.r[2].y, 0.0f + m.r[3].y);
    t.r[2] = vec(0.0f + m.r[0].z, 0.0f + m.r[1].z, m.r[2].z, 0.0f + m.r[3].z);
    t.r[3] = vec(0.0f + m.r[0].w, 0.0f + m.r[1].w, 0.0f + m.r[2].w, m.r[3].w);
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

/* xyz times a factor from a division */
static inline Vec scale3q(Vec v, double q)
{
    return vec((float)(v.x * q), (float)(v.y * q), (float)(v.z * q), v.w);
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

/* 1 / sqrt(x); a very small x counts as zero */
static inline double vuInvSqrt(float x)
{
    x = __builtin_fabsf(x);
    return x < 1.17549435e-38f ? VU0_MAX : 1.0f / __builtin_sqrtf(x);
}

static inline Vec scale4(Vec v, float s)
{
    return vec(v.x * s, v.y * s, v.z * s, v.w * s);
}

static inline float length(Vec v)
{
    return vuSqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

/* 1 / x */
static inline double vuInv(float x)
{
    return __builtin_fabsf(x) < 1.17549435e-38f ? __builtin_copysign(VU0_MAX, x) : 1.0f / x;
}

/* Rotations as whole matrices: the VU0 code multiplies by the zeros too, and that decides the sign of a zero result. */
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
static inline Mtx inverse(Mtx m)
{
    Vec t = m.r[3], r;
    m.r[3] = vec(0.0f, 0.0f, 0.0f, t.w);
    m = transpose(m);
    r = apply(m, vec(t.x, t.y, t.z, 0.0f));
    m.r[3] = vec(0.0f - r.x, 0.0f - r.y, 0.0f - r.z, t.w);
    return m;
}

#endif
