// native_makelists.h
// C++ reference of the original stock thin-river mesh builder
//   TerrainPiece::MakeLists (exe 0x005E4980)
// recovered from CivilizationV_DX11.exe and verified vertex-for-vertex against
// Unicorn runs of the original (see verify_makelists_ref.py).
//
// Input:  left / right bank curves (Vec3 per station; z is ignored, heights are used)
//         heights per station (world-space z value stored in the row vec3, e.g. 12.0)
//         flag: the centre row's flag byte (row +0x0c)
//         overlay: [MapGrid+0xb4..0xbc] (0,0,0 when unknown)
//         gridFlagZero: global [0xc16520] == 0 (true in our emulator runs)
// Output: 32-byte vertices (8 floats) and 32-bit indices, as the original.
#pragma once
#include <vector>
#include <cstdint>
#include <cmath>
#include "native_river_ref.h"

namespace nativeriver {

struct Vertex32 { float f[8]; };

struct MakeListsResult {
    std::vector<Vertex32> vertices;
    std::vector<uint32_t> indices;
};

inline float SplineScalar(const std::vector<float>& p, float t, int n)
{
    int k = (int)t;
    float f = t - (float)std::floor(t);
    int pp = k;
    if (n > 0 && k >= n - 2) { pp = k - 1; f = 1.0f; }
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
    float v = p[pp] * w0 + p[pp + 1] * w1 + p[pp + 2] * w2;
    return v;
}

inline MakeListsResult BuildStockMesh(const std::vector<Vec3>& leftCurve,
                                      const std::vector<Vec3>& rightCurve,
                                      const std::vector<float>& heights,
                                      bool flag,
                                      Vec3 overlay = Vec3{0, 0, 0},
                                      bool gridFlagZero = true)
{
    MakeListsResult out;
    const int n = (int)leftCurve.size();
    if (n < 4) return out;
    const int steps = 10 * (n - 2) + 1;
    // rows carry heights as their z coordinate (the original copies the row
    // points and replaces z with the heights row before splining)
    std::vector<Vec3> L(n), R(n);
    for (int i = 0; i < n; ++i) {
        L[i] = Vec3{leftCurve[i].x, leftCurve[i].y, heights[i]};
        R[i] = Vec3{rightCurve[i].x, rightCurve[i].y, heights[i]};
    }
    float acc = flag ? 0.0f : 640.0f;
    bool havePrev = false;
    float prevMidX = 0.0f, prevMidY = 0.0f;
    for (int k = 0; k < steps; ++k) {
        const float s = k * 0.1f;
        const float t = (float)(n - 2) - s;
        // spline evaluation (z uses heights via the point z; clamp as original)
        auto eval = [&](const std::vector<Vec3>& P) -> Vec3 {
            int kk = (int)t;
            float f = t - (float)std::floor(t);
            int pp = kk;
            if (kk >= n - 2) { pp = kk - 1; f = 1.0f; }
            float w0, w1, w2;
            if (kk == 0) { w0 = f * f - 2 * f + 1; w1 = -1.5f * f * f + 2 * f; w2 = 0.5f * f * f; }
            else { w0 = 0.5f * f * f - f + 0.5f; w1 = -f * f + f + 0.5f; w2 = 0.5f * f * f; }
            Vec3 o;
            o.x = P[pp].x * w0 + P[pp + 1].x * w1 + P[pp + 2].x * w2;
            o.y = P[pp].y * w0 + P[pp + 1].y * w1 + P[pp + 2].y * w2;
            o.z = P[pp].z * w0 + P[pp + 1].z * w1 + P[pp + 2].z * w2;
            return o;
        };
        Vec3 A = eval(L), B = eval(R);
        const float ax = A.x - overlay.x, ay = A.y * 0.866f - overlay.y;
        const float bx = B.x - overlay.x, by = B.y * 0.866f - overlay.y;
        // accumulated raw midpoint path length (pre-0.866 coordinates)
        const float midX = (A.x + B.x) * 0.5f, midY = (A.y + B.y) * 0.5f;
        if (havePrev) acc += std::sqrt((midX - prevMidX) * (midX - prevMidX) + (midY - prevMidY) * (midY - prevMidY));
        prevMidX = midX; prevMidY = midY; havePrev = true;
        float z = (A.z - overlay.z) * (0.2f / 255.0f);
        if (gridFlagZero) z += 0.25f;
        if (z < 10.9f) z += 0.25f;
        if (!flag && s < 1.1f) z += 0.5f;
        const float dx = ax - bx, dy = ay - by;
        const float width = std::sqrt(dx * dx + dy * dy);
        const float fw = width * 0.05f;
        const float vA = (0.5f - 0.5f * fw) * 0.8f;
        const float vB = ((0.5f + 0.5f * fw) * 4.0f + 1.0f) * 0.2f;
        const float remaining = (float)(n - 2) + 0.0001f - s;
        float cc;
        if (remaining < 1.0f) cc = 1.0f - remaining * 0.5f;
        else if (acc * 0.00819672f > 0.5f) cc = 0.5f;
        else cc = acc * 0.00819672f;
        const float u = acc * 0.01f;
        Vertex32 va = {{ax, ay, z, u, vA, cc, 0.0f, 0.0f}};
        Vertex32 vb = {{bx, by, z, u, vB, cc, 1.0f, 0.0f}};
        out.vertices.push_back(va);
        out.vertices.push_back(vb);
        if (k > 0) {
            const uint32_t i = (uint32_t)(2 * k);
            out.indices.push_back(i - 2); out.indices.push_back(i); out.indices.push_back(i + 1);
            out.indices.push_back(i - 2); out.indices.push_back(i + 1); out.indices.push_back(i - 1);
        }
    }
    return out;
}

} // namespace nativeriver
