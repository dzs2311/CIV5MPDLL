// native_river_ref.h
// Standalone reference implementation of the river algorithms recovered from
// CivilizationV_DX11.exe (2026-11-10 build) by the decompilation notes in
// D:\Civ5Projects\projects\civ5-decomp\build\notes\.
//
// Header-only, no dependencies. These are the formulas the original EXE uses:
//   - quadratic spline (0x005E46D0) and its derivative (0x0062BDE0)
//   - bank width profile (0x00632D00)
//   - two-pass carve (0x006324B0 / 0x006326E0)
// They are provided as building blocks for SP64's own Great River mesh / carve.
#pragma once
#include <cmath>

namespace nativeriver {

struct Vec3 { float x = 0, y = 0, z = 0; };

// ---------------------------------------------------------------------------
// 0x005E46D0: quadratic spline evaluation over P0,P1,P2 at parameter t.
// k = (int)t, f = t - floor(t).  If k >= n-2 the original clamps to the last
// segment (k=1, f=1).  n is the control point count (pass 0 to skip clamping).
// ---------------------------------------------------------------------------
inline Vec3 EvalSpline(const Vec3& p0, const Vec3& p1, const Vec3& p2, float t, int n = 0)
{
    int k = (int)t;
    float f = t - (float)std::floor(t);
    if (n > 0 && k >= n - 2) { f = 1.0f; k = 1; }
    float w0, w1, w2;
    if (k == 0) {
        w0 = f * f - 2.0f * f + 1.0f;
        w1 = -1.5f * f * f + 2.0f * f;
        w2 = 0.5f * f * f;
    } else {
        w0 = 0.5f * f * f - f + 0.5f;
        w1 = -f * f + f + 0.5f;
        w2 = 0.5f * f * f;
    }
    Vec3 o;
    o.x = p0.x * w0 + p1.x * w1 + p2.x * w2;
    o.y = p0.y * w0 + p1.y * w1 + p2.y * w2;
    o.z = p0.z * w0 + p1.z * w1 + p2.z * w2;
    return o;
}

// 0x0062BDE0: derivative of the same spline.
inline Vec3 EvalSplineDerivative(const Vec3& p0, const Vec3& p1, const Vec3& p2, float t, int n = 0)
{
    int k = (int)t;
    float f = t - (float)std::floor(t);
    if (n > 0 && k >= n - 2) { f = 1.0f; k = 1; }
    float w0, w1, w2;
    if (k == 0) { w0 = 2.0f * f - 2.0f; w1 = 2.0f - 3.0f * f; w2 = f; }
    else        { w0 = f - 1.0f;        w1 = 1.0f - 2.0f * f; w2 = f; }
    Vec3 o;
    o.x = p0.x * w0 + p1.x * w1 + p2.x * w2;
    o.y = p0.y * w0 + p1.y * w1 + p2.y * w2;
    o.z = p0.z * w0 + p1.z * w1 + p2.z * w2;
    return o;
}

// ---------------------------------------------------------------------------
// 0x00632D00: bank half-widths for station j of a row of n stations.
//   base: ramp accumulator for this station (min(1, ramp+0.75) each station;
//         the first station has base = 0.75, the rest 1.0).
//   flag: the row's flag byte (centre row +0xc).
//   rnd:  returns a value in [0,maxExclusive), like rand()%maxExclusive.
// The original consumes RNG in the order below; keep it to reproduce shapes.
// ---------------------------------------------------------------------------
template <class Rnd>
inline void BankHalfWidths(int j, int n, bool flag, float base, Rnd&& rnd, float& wA, float& wB)
{
    const int nTail = n - 4;
    if (j < 2 || (j >= nTail && flag)) {
        wA = wB = base + 0.405f;
    } else if (j < 4) {
        wA = wB = base + 0.705f;
    } else if (j < 6) {
        wA = wB = base + 1.605f;
    } else {
        wA = base + 0.405f + (float)rnd(5);
        wB = base + 0.405f + (float)rnd(5);
    }
    if (!flag && j >= n - 6 && j >= 1) {
        wA = base + 0.405f + (float)rnd(3);
        wB = base + 0.405f + (float)rnd(3);
    }
    if (flag && j >= n - 4) {
        const float k = (float)(j - n + 8);            // 4,5,6,7
        const float q = k * k * 0.35f * (5.0f / 6.0f);
        wA += q;
        wB += q;
    }
}

// ---------------------------------------------------------------------------
// 0x006324B0: first carve pass (blend to target, can raise or lower).
// Heights are normalized to 0..1 (uint16 / 65535).
// Returns the new normalized height.
// ---------------------------------------------------------------------------
inline float CarvePass1(float oldNorm, float targetNorm, float w)
{
    if (w < 0.0f) w = 0.0f;
    if (w > 1.0f) w = 1.0f;
    return oldNorm * (1.0f - w) + targetNorm * w;
}

// 0x006326E0: second carve pass (lower only, sin bump, floor).
//   w    = interpolated vertex[4]  (1 inside the river band, 0 at the outer
//          feather edge 15 world units outside the bank)
//   w3   = interpolated vertex[3]  (centre-ness weight; 0.05/3 bump amplitude)
//   floorNorm = 0.23533989f - 0.06f
// Returns the new normalized height.
inline float CarvePass2(float oldNorm, float targetNorm, float w, float w3, float floorNorm = 0.23533989f - 0.06f)
{
    float w2 = w3 * 3.0f;
    if (w2 < 0.0f) w2 = 0.0f;
    if (w2 > 1.0f) w2 = 1.0f;
    const float bump = std::sin(w2 * 0.5f * 3.1415f) * 0.05f * (1.0f / 3.0f);
    float nh = oldNorm * (1.0f - w) + (targetNorm - bump) * w;
    if (nh > oldNorm) nh = oldNorm;                    // lower only
    if (nh < floorNorm) nh = (oldNorm < floorNorm) ? oldNorm : floorNorm;
    return nh;
}

// Type replacement threshold of pass 1: new uint16 height <= 0x88B8.
inline bool Pass1ChangesTerrainType(float newNorm)
{
    return newNorm * 65535.0f <= 35000.0f;
}

// Normalized height -> world Z: (value/255) * m_fScale, value = norm*65535.
// For the map used in the notes m_fScale = 0.2 -> normalized 1.0 = 51.4 world units.
inline float NormToWorld(float norm, float fScale = 0.2f)
{
    return norm * (65535.0f / 255.0f) * fScale;
}

} // namespace nativeriver
