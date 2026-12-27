#include "native_makelists.h"
#include <cstdio>
#include <cmath>
#include <vector>
using namespace nativeriver;

static int check(const char* name, const MakeListsResult& r, int n)
{
    int fails = 0;
    const int expV = 2 * (10 * (n - 2) + 1), expI = 6 * (10 * (n - 2));
    if ((int)r.vertices.size() != expV || (int)r.indices.size() != expI) {
        std::printf("%s: count mismatch V=%zu I=%zu\n", name, r.vertices.size(), r.indices.size()); ++fails;
    }
    return fails;
}

int main()
{
    int fails = 0;
    const int N = 8;
    std::vector<Vec3> L(N), R(N); std::vector<float> H(N, 12.0f);
    for (int i = 0; i < N; ++i) { L[i] = Vec3{10.0f * i, 6.0f, 12.0f}; R[i] = Vec3{10.0f * i, -6.0f, 12.0f}; }
    // straight flag=0
    MakeListsResult a = BuildStockMesh(L, R, H, false);
    fails += check("straight flag0", a, N);
    auto near = [&](float x, float y, float eps = 2e-3f) { if (std::fabs(x - y) > eps) { std::printf("  expected %g got %g\n", y, x); ++fails; } };
    near(a.vertices[0].f[0], 65.0f); near(a.vertices[0].f[1], 5.196f); near(a.vertices[0].f[2], 1.0094f, 5e-3f);
    near(a.vertices[0].f[3], 6.4f); near(a.vertices[0].f[4], 0.19216f, 5e-4f); near(a.vertices[0].f[5], 0.5f);
    near(a.vertices[1].f[4], 0.80784f, 5e-4f); near(a.vertices[1].f[6], 1.0f);
    near(a.vertices[22].f[2], 0.5094f, 5e-3f);
    near(a.vertices[120].f[0], 0.0001f); near(a.vertices[120].f[3], 7.05f, 5e-3f);
    near(a.vertices[120].f[5], 0.99995f, 2e-4f);
    if (a.indices.size() >= 6 && !(a.indices[0] == 0 && a.indices[1] == 2 && a.indices[2] == 3 && a.indices[3] == 0 && a.indices[4] == 3 && a.indices[5] == 1)) {
        std::printf("  first indices wrong\n"); ++fails;
    }
    // curved flag=0
    for (int i = 0; i < N; ++i) { float y = 15.0f * std::sin(0.5f * i); L[i] = Vec3{10.0f * i, y + 6.0f, 12.0f}; R[i] = Vec3{10.0f * i, y - 6.0f, 12.0f}; }
    MakeListsResult b = BuildStockMesh(L, R, H, false);
    fails += check("curved flag0", b, N);
    near(b.vertices[0].f[1], 3.834f); near(b.vertices[2].f[3], 6.41241f, 5e-4f); near(b.vertices[4].f[3], 6.42479f, 5e-4f);
    // straight flag=1
    for (int i = 0; i < N; ++i) { L[i] = Vec3{10.0f * i, 6.0f, 12.0f}; R[i] = Vec3{10.0f * i, -6.0f, 12.0f}; }
    MakeListsResult c = BuildStockMesh(L, R, H, true);
    fails += check("straight flag1", c, N);
    near(c.vertices[0].f[3], 0.0f); near(c.vertices[0].f[5], 0.0f); near(c.vertices[2].f[3], 0.01f); near(c.vertices[2].f[5], 0.00819672f, 2e-5f);
    std::printf(fails ? "FAILED %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
