/* The VU0 helpers of ico2/sugipon/include/sugiCommon.h as plain C (see vu0.h). */
#include "vu0.h"

/* dot(plane.xyz, pos.xyz) + plane.w */
float plane_distance(const void *pos, const void *plane)
{
    Vec v = load(pos), p = load(plane);
    VU0(tinyVec(pos) | tinyVec(plane), return A(dot3(v, p, z), p.w, z));
}

float distance_squared(const void *a, const void *b)
{
    Vec v;
    VU0(tinyDiff(a, b), v = sub(load(a), load(b), z); return dot3(v, v, z));
}

float distance_squared_xz(const void *a, const void *b)
{
    Vec v;
    VU0(tinyDiff(a, b), v = sub(load(a), load(b), z); return A(M(v.x, v.x, z), M(v.z, v.z, z), z));
}
