#include "native_river_ref.h"
#include <cstdio>
#include <cmath>
using namespace nativeriver;

int main()
{
    int fails = 0;
    // 1. spline partition of unity
    for (int k = 0; k <= 2; ++k) {
        for (float f = 0.0f; f <= 1.0f; f += 0.125f) {
            float t = k + f;
            Vec3 o = EvalSpline(Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}, t, 0);
            float s = o.x + o.y + o.z;
            if (std::fabs(s - 1.0f) > 1e-4f) { std::printf("FAIL sum k=%d f=%.3f s=%.6f\n", k, f, s); ++fails; }
        }
    }
    // 2. derivative vs finite difference (interior segment k=1)
    {
        float t = 1.37f; Vec3 p0{1, 2, 3}, p1{2, -1, 0}, p2{0.5f, 4, -2};
        Vec3 d = EvalSplineDerivative(p0, p1, p2, t, 0);
        Vec3 a = EvalSpline(p0, p1, p2, t + 1e-3f, 0), b = EvalSpline(p0, p1, p2, t - 1e-3f, 0);
        float fx = (a.x - b.x) / 2e-3f, fy = (a.y - b.y) / 2e-3f, fz = (a.z - b.z) / 2e-3f;
        if (std::fabs(fx - d.x) > 1e-2f || std::fabs(fy - d.y) > 1e-2f || std::fabs(fz - d.z) > 1e-2f) {
            std::printf("FAIL derivative (%g,%g,%g) vs (%g,%g,%g)\n", d.x, d.y, d.z, fx, fy, fz); ++fails;
        }
    }
    // 3. bank widths: row n=20, flag=false; deterministic rnd returns 2
    {
        auto rnd = [](int m) { (void)m; return 2; };
        float wA, wB;
        BankHalfWidths(0, 20, false, 0.75f, rnd, wA, wB);
        if (std::fabs(wA - (0.75f + 0.405f)) > 1e-4f) { std::printf("FAIL bank j=0 %g\n", wA); ++fails; }
        BankHalfWidths(3, 20, false, 1.0f, rnd, wA, wB);
        if (std::fabs(wA - 1.705f) > 1e-4f) { std::printf("FAIL bank j=3 %g\n", wA); ++fails; }
        BankHalfWidths(5, 20, false, 1.0f, rnd, wA, wB);
        if (std::fabs(wA - 2.605f) > 1e-4f) { std::printf("FAIL bank j=5 %g\n", wA); ++fails; }
        BankHalfWidths(10, 20, false, 1.0f, rnd, wA, wB);
        if (std::fabs(wA - (1.0f + 0.405f + 2)) > 1e-4f) { std::printf("FAIL bank j=10 %g\n", wA); ++fails; }
        BankHalfWidths(19, 20, true, 1.0f, rnd, wA, wB);   // end quad: k = 19-20+8 = 7
        float q = 7 * 7 * 0.35f * (5.0f / 6.0f);
        if (std::fabs(wA - (1.0f + 0.405f + q)) > 1e-4f) { std::printf("FAIL bank j=19 %g\n", wA); ++fails; }
    }
    // 4. pass2 only lowers and clamps
    {
        float nh = CarvePass2(0.30f, 0.20f, 1.0f, 1.0f);
        if (!(nh < 0.30f)) { std::printf("FAIL pass2 lower %g\n", nh); ++fails; }
        float lo = CarvePass2(0.20f, 0.05f, 1.0f, 1.0f);
        if (lo < 0.23533989f - 0.06f - 1e-5f) { std::printf("FAIL pass2 floor %g\n", lo); ++fails; }
    }
    // 5. unit conversion
    {
        float w = NormToWorld(0.05f / 3.0f);
        if (std::fabs(w - 0.8567f) > 0.01f) { std::printf("FAIL bump world %g\n", w); ++fails; }
        else std::printf("bump_max = %.4f world units (sz=0.2)\n", w);
    }
    std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
