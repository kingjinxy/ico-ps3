/*
 * C versions of the VU0 assembly in the game's own files, one function for each kind of block (see vu0.h, vu0game.h).
 * What later code reads from VU0 registers is kept: the current matrix, the clipping flags, the shadow strip.
 */
#include "vu0.h"
#include "vu0game.h"

INLINE Vec point(const void *p)
{
    Vec v = load(p);
    v.w = 1.0f;
    return v;
}

void vu0ApplyPoint(void *dst, const void *m, const void *p)
{
    VU0(tinyMtx(m) | tinyVec(p), store(dst, apply(loadM(m), point(p), z)));
}

void vu0ApplyDirection(void *dst, const void *m, const void *v)
{
    const float *f = m;
    Vec a = load(f), b = load(f + 4), c = load(f + 8), u = load(v);
    VU0(tinyBelow(m, 12, TINY) | tinyVec(v),
        store(dst, vec(A(A(M(a.x, u.x, z), M(b.x, u.y, z), z), M(c.x, u.z, z), z),
                       A(A(M(a.y, u.x, z), M(b.y, u.y, z), z), M(c.y, u.z, z), z),
                       A(A(M(a.z, u.x, z), M(b.z, u.y, z), z), M(c.z, u.z, z), z),
                       A(A(M(a.w, u.x, z), M(b.w, u.y, z), z), M(c.w, u.z, z), z))));
}

/* the current matrix times a vector whose memory is p */
INLINE Vec applyCurrent(const void *p, Vec v)
{
    VU0(tinyMtx(&vu0Current) | tinyVec(p), return apply(vu0Current, v, z));
}

void vu0ApplyCurrentPoint(void *dst, const void *p)
{
    store(dst, applyCurrent(p, point(p)));
}

/* a + b * s over xyz; the result can be tiny whatever the check of the inputs says, so it always flushes */
INLINE Vec addScaled(Vec a, Vec b, float s)
{
    return vec(A(a.x, M(b.x, s, 1), 1), A(a.y, M(b.y, s, 1), 1), A(a.z, M(b.z, s, 1), 1), a.w);
}

void vu0AddWeightedPoint(void *dst, const void *p, float weight)
{
    store(dst, addScaled(load(dst), applyCurrent(p, point(p)), weight));
}

void vu0RotTransYXZ(const void *t, float cx, float sx, float cy, float sy, float cz, float sz)
{
    vu0Current.r[3] = applyCurrent(t, load(t));
    VU0(tinyMtx(&vu0Current), vu0Current = mul(vu0Current, rotY(cy, sy), z));
    VU0(tinyMtx(&vu0Current), vu0Current = mul(vu0Current, rotX(cx, sx), z));
    VU0(tinyMtx(&vu0Current), vu0Current = mul(vu0Current, rotZ(cz, sz), z));
}

static unsigned int clipFlags; /* vi18 */

static int clip(Vec v, float w)
{
    int f;
    w = flush(__builtin_fabsf(w));
    f = (flush(v.x) > w) | (flush(v.x) < -w) << 1 | (flush(v.y) > w) << 2 | (flush(v.y) < -w) << 3 |
        (flush(v.z) > w) << 4 | (flush(v.z) < -w) << 5;
    clipFlags = (clipFlags << 6 | f) & 0xFFFFFF;
    return clipFlags;
}

int vu0Clip(const void *p)
{
    Vec v = load(p);
    return clip(v, v.w);
}

int vu0ClipCurrentPoint(const void *p)
{
    Vec v = applyCurrent(p, point(p));
    return clip(v, v.w);
}

int vu0ClipCurrentPointAt(const void *p, float w)
{
    return clip(applyCurrent(p, point(p)), w);
}

INLINE void project(void *dst, Vec v)
{
    double q = vuInv(v.w);
    store(dst, vec(mulq(v.x, q, 1), mulq(v.y, q, 1), mulq(v.z, q, 1), mulq(v.w, q, 1)));
}

void vu0ProjectXYZW(void *dst, const void *p)
{
    project(dst, applyCurrent(p, load(p)));
}

/* tiny numbers become 0 as integers anyway */
INLINE Vec projectForInt(const void *p)
{
    Vec v = applyCurrent(p, load(p));
    return scale3q(v, vuInv(v.w), 0);
}

int vu0ProjectZ(const void *p)
{
    return (int)projectForInt(p).z;
}

void vu0ProjectI4(volatile int *dst, const void *p)
{
    Vec v = projectForInt(p);
    dst[0] = (int)(v.x * 16.0f), dst[1] = (int)(v.y * 16.0f), dst[2] = (int)(v.z * 16.0f);
}

INLINE float hold(float x, float lo, float hi)
{
    x = x > lo ? x : lo;
    return x < hi ? x : hi;
}

void vu0ProjectClampI4(void *dst, const void *p, float lo, float hi)
{
    Vec v = projectForInt(p);
    int *d = dst;
    d[0] = (int)(hold(v.x, lo, hi) * 16.0f), d[1] = (int)(hold(v.y, lo, hi) * 16.0f);
    d[2] = (int)(v.z * 16.0f), d[3] = (int)(v.w * 16.0f);
}

/* p + (b - a) * q for one coordinate, a last */
INLINE float cut(float a, float b, double q)
{
    return A(mulq(S(b, a, 1), q, 1), a, 1);
}

/* a / b as the VU's divider gives it: 0 / 0 and x / 0 are the largest number */
INLINE double divide(float a, float b)
{
    a = flush(a), b = flush(b);
    if (b == 0.0f) {
        return __builtin_signbit(a) != __builtin_signbit(b) ? -VU0_MAX : VU0_MAX;
    }
    return flush(a / b);
}

void vu0CutX(float *dst, const float *a, const float *b, float x)
{
    double q = divide(S(x, a[0], 1), S(b[0], a[0], 1));
    float y = cut(a[1], b[1], q), z = cut(a[2], b[2], q);
    dst[0] = x, dst[1] = y, dst[2] = z;
}

void vu0CutY(float *dst, const float *a, const float *b, float y)
{
    double q = divide(S(y, a[1], 1), S(b[1], a[1], 1));
    float x = cut(a[0], b[0], q), z = cut(a[2], b[2], q);
    dst[0] = x, dst[1] = A(0.0f, y, 1), dst[2] = z;
}

void vu0CutNear(float *a, const float *b)
{
    double q = divide(S(1.0f, a[2], 1), S(b[2], a[2], 1));
    float x = cut(a[0], b[0], q), y = cut(a[1], b[1], q);
    a[0] = x, a[1] = y, a[2] = 1.0f;
}

float vu0LengthSquare(const void *v)
{
    Vec u = load(v);
    VU0(tinyVec(v), return dot3(u, u, z));
}

float vu0LengthSquareXZ(const void *v)
{
    Vec u = load(v);
    VU0(tinyVec(v), return A(M(u.x, u.x, z), M(u.z, u.z, z), z));
}

float vu0InvSqrt(float x)
{
    return (float)vuInvSqrt(x);
}

float vu0InvLengthXZ(const void *v)
{
    return (float)vuInvSqrt(vu0LengthSquareXZ(v));
}

float vu0SubInvLength(void *dst, const void *a, const void *b)
{
    Vec v;
    VU0(tinyDiff(a, b), v = sub(load(a), load(b), z); store(dst, v); return (float)vuInvSqrt(dot3(v, v, z)));
}

void vu0AddScaledXYZ(void *dst, const void *a, const void *b, float s)
{
    Vec v = load(a), u = load(b);
    VU0(tinyVec(a) | tinyVec(b) | tinyFloat(s), u = scale3(u, s, z));
    store(dst, vec(A(v.x, u.x, 1), A(v.y, u.y, 1), A(v.z, u.z, 1), v.w));
}

void vu0ScaleXZ(void *dst, const void *v, float s)
{
    Vec u = load(v);
    store(dst, vec(M(u.x, s, 1), u.y, M(u.z, s, 1), u.w));
}

float vu0QuatDot(const void *a, const void *b)
{
    Vec v = load(a), u = load(b);
    VU0(tinyVec(a) | tinyVec(b), return dot4(v.x, u.x, v.y, u.y, v.z, u.z, v.w, u.w, z));
}

void vu0QuatMul(void *dst, const void *a, const void *b)
{
    Vec v = load(a), u = load(b);
    VU0(tinyVec(a) | tinyVec(b),
        Vec c = cross(u, v, z);
        store(dst, vec(A(A(M(u.x, v.w, z), M(v.x, u.w, z), z), c.x, z), A(A(M(u.y, v.w, z), M(v.y, u.w, z), z), c.y, z),
                       A(A(M(u.z, v.w, z), M(v.z, u.w, z), z), c.z, z), S(M(v.w, u.w, z), dot3(v, u, z), z))));
}

/* With x, y, k (z) and w times the root of 2. The sums with 0 are the PS2's; they turn -0 into 0. */
void vu0QuatToRotation(void *dst, const void *q)
{
    const float r = 1.41421356f;
    Vec v = load(q);
    float *d = dst;
    VU0(tinyVec(q),
        float x = M(A(v.x, 0.0f, z), r, z), y = M(A(v.y, 0.0f, z), r, z), k = M(A(v.z, 0.0f, z), r, z), w = M(v.w, r, z);
        float xx = M(x, x, z), yy = M(y, y, z), kk = M(k, k, z), xy = M(x, y, z), kx = M(k, x, z), yk = M(y, k, z);
        float xw = M(x, w, z), yw = M(y, w, z), kw = M(k, w, z);
        store(d, vec(S(1.0f, A(kk, yy, z), z), S(xy, kw, z), A(A(kx, yw, z), 0.0f, z), 0.0f));
        store(d + 4, vec(A(A(xy, kw, z), 0.0f, z), S(1.0f, A(xx, kk, z), z), S(yk, xw, z), 0.0f));
        store(d + 8, vec(S(kx, yw, z), A(A(yk, xw, z), 0.0f, z), S(1.0f, A(yy, xx, z), z), 0.0f)));
}

/* The last three edges, as the PS2 keeps them in vf10 to vf15 (vertices) and vf20 to vf25 (projected). The PS2 moves them down by one for each
 * new edge; here the place where they begin moves, as copies of what was just stored stall the PPU. */
static struct {
    Vec dir;    /* vf1 */
    Vec p[6];   /* two rows of three: the edges' first ends, their second ends */
    Vec v[6];   /* the same, projected */
    Vec end[2]; /* vf18, vf19: the newest edge around the screen's middle */
    int first;  /* where the oldest edge is */
    int tiny, tinyEdge[3]; /* are there small numbers in the matrix and direction, or in an edge? */
} volume;

/* the place of edge i (0 to 2), and of vertex i (0 to 5) */
INLINE int edgeAt(int i)
{
    i += volume.first;
    return i < 3 ? i : i - 3;
}

INLINE int vertexAt(int i)
{
    return i < 3 ? edgeAt(i) : edgeAt(i - 3) + 3;
}

void vu0VolumeStart(const void *m, const void *dir)
{
    vu0Current = loadM(m);
    volume.dir = load(dir);
    volume.tiny = tinyMtx(m) | tinyBelow(dir, 4, TINY_LENGTH);
}

/* The usual path calculates plainly, stores nothing until the end, and leaves the edge to the slow one (z = 1 everywhere) when a flush could matter:
 * with vertices of at least 2^-10 (or 0) and a direction of at least 2^-28, no difference, product or difference of products gets below 2^-126; the
 * products with 1 / w and the last sums still can, and are looked at. The slow one takes 0 there too, with the same result. */
INLINE float keepEdge(Vec a, Vec b, Vec va, Vec vb, Vec ea, Vec eb, void *oa, void *ob, float facing)
{
    int i = edgeAt(2);
    volume.p[i] = a, volume.p[i + 3] = b, volume.v[i] = va, volume.v[i + 3] = vb;
    volume.end[0] = ea, volume.end[1] = eb;
    store(oa, ea), store(ob, eb);
    return facing;
}

static __attribute__((noinline, cold)) float volumeEdgeTiny(const void *a, const void *b, const void *origin, void *oa, void *ob)
{
    Vec pa = point(a), pb = point(b), o = load(origin), va, vb, n, p1 = volume.p[edgeAt(1)];
    project(&va, applyCurrent(a, pa)), project(&vb, applyCurrent(b, pb));
    n = cross(sub(volume.p[edgeAt(0)], p1, 1), sub(pa, p1, 1), 1);
    return keepEdge(pa, pb, va, vb, sub(va, o, 1), sub(vb, o, 1), oa, ob,
                    A(A(A(0.0f, M(volume.dir.x, n.x, 1), 1), M(volume.dir.y, n.y, 1), 1), M(volume.dir.z, n.z, 1), 1));
}

#define LOW(x) __builtin_expect(!(__builtin_fabsf(x) >= 1.17549435e-38f), 0)

float vu0VolumeEdge(const void *a, const void *b, const void *origin, void *oa, void *ob)
{
    Vec pa, pb, va, vb, n, o, p1;
    float q, facing;
    volume.first = edgeAt(1);
    volume.tinyEdge[edgeAt(2)] = tinyBelow(a, 4, 0x3A800000) | tinyBelow(b, 4, 0x3A800000);
    if (__builtin_expect(volume.tiny | volume.tinyEdge[0] | volume.tinyEdge[1] | volume.tinyEdge[2] | tinyVec(origin), 0)) {
        goto tiny;
    }
    pa = point(a), p1 = volume.p[edgeAt(1)];
    n = cross(sub(volume.p[edgeAt(0)], p1, 0), sub(pa, p1, 0), 0);
    facing = 0.0f + volume.dir.x * n.x + volume.dir.y * n.y;
    if (LOW(facing)) goto tiny;
    facing += volume.dir.z * n.z;
    if (LOW(facing)) goto tiny;
    va = applyWith(vu0Current, pa, 0);
    if (LOW(va.w)) goto tiny;
    q = 1.0f / va.w, va = scale4(va, q, 0);
    if (LOW(q) || LOW(va.x) || LOW(va.y) || LOW(va.z) || LOW(va.w)) goto tiny;
    pb = point(b), vb = applyWith(vu0Current, pb, 0);
    if (LOW(vb.w)) goto tiny;
    q = 1.0f / vb.w, vb = scale4(vb, q, 0);
    if (LOW(q) || LOW(vb.x) || LOW(vb.y) || LOW(vb.z) || LOW(vb.w)) goto tiny;
    o = load(origin);
    return keepEdge(pa, pb, va, vb, sub(va, o, 0), sub(vb, o, 0), oa, ob, facing);
tiny:
    return volumeEdgeTiny(a, b, origin, oa, ob);
}

/* moves an end (0 or 1) of the newest edge to t of the way from the other end */
void vu0VolumeSlide(int end, float t, const void *origin)
{
    Vec *v = &volume.v[vertexAt(end ? 5 : 2)], r = blend(volume.end[!end], S(1.0f, t, 1), volume.end[end], t, 1);
    r.w = v->w;
    *v = add(r, load(origin), 1);
}

float vu0VolumeFaceZ(int a, int b, int c)
{
    Vec m = volume.v[vertexAt(b - 20)], v = volume.v[vertexAt(a - 20)], u = volume.v[vertexAt(c - 20)];
    return A(0.0f, S(M(S(v.x, m.x, 1), S(u.y, m.y, 1), 1), M(S(u.x, m.x, 1), S(v.y, m.y, 1), 1), 1), 1);
}

void vu0VolumeVerts(void *dst)
{
    int i, *d = dst;
    for (i = 0; i < 6; i++, d += 4) {
        Vec v = volume.v[vertexAt(i)];
        d[0] = (int)(v.x * 16.0f), d[1] = (int)(v.y * 16.0f), d[2] = (int)(v.z * 16.0f), d[3] = (int)(v.w * 16.0f);
    }
}
