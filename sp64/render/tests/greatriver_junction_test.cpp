// Standalone CPU test: clang++ -std=c++17 greatriver_junction_test.cpp
#include "../../server/src/render/srv_greatriver_clip.h"
#include <cassert>
#include <cstdio>

using namespace srvrender::greatriver::junction;

static Vertex vertex(float x, float y)
{
	return {x, y, x - y, x * 0.01f, y * 0.01f, 0.25f + x * 0.001f, 0.5f + y * 0.001f, 0};
}

static std::vector<Triangle> strip(Vertex a, Vertex b, Vertex c, Vertex d)
{
	return {{a, b, c}, {a, c, d}};
}

int main()
{
	assert(endBlend(100, 5) == 0 && endBlend(5, 5) == 0);
	assert(endBlend(2.5f, 5) == 0.5f && endBlend(0, 5) == 1);
	assert(endBlend(-1, 5) == 1);
	const auto stem = strip(vertex(-40, -5), vertex(40, -5), vertex(40, 5), vertex(-40, 5));
	const auto sideBranch = strip(vertex(-2, 0), vertex(2, 0), vertex(2, 20), vertex(-2, 20));
	const auto tangent = strip(vertex(40, -5), vertex(45, -5), vertex(45, 5), vertex(40, 5));
	const auto acute = strip(vertex(1, -1), vertex(38, 8), vertex(37, 11), vertex(0, 2));
	const auto opposite = strip(vertex(-25, -18), vertex(-22, -20), vertex(1, 0), vertex(-3, 0));
	Coverage coverage;
	float area = 0;
	std::vector<Triangle> drawn;
	auto emit = [&](const Triangle& t) {
		assert(side(t[0], t[1], t[2]) > 0);
		for (const auto& earlier : drawn) {
			std::vector<Polygon> unused;
			// Floating-point points on a previously cut boundary can differ by
			// a few ulps; a negligible sliver is not a visible overlap.
			const Polygon p(t.begin(), t.end());
			if (subtract(p, earlier, unused)) {
				float residual = area2(p);
				for (const auto& piece : unused) residual -= area2(piece);
				assert(std::fabs(residual) < 0.002f);
			}
		}
		for (const auto& v : t) {
			const auto expected = vertex(v[0], v[1]);
			for (size_t k = 2; k < v.size(); ++k) assert(std::fabs(v[k] - expected[k]) < 0.0001f);
		}
		area += side(t[0], t[1], t[2]) * 0.5f;
		drawn.push_back(t);
	};
	coverage.append(stem, emit);
	assert(std::fabs(area - 800) < 0.001f);
	coverage.append(sideBranch, emit);
	assert(std::fabs(area - 860) < 0.001f); // 20 square units clipped, 60 remain
	coverage.append(sideBranch, emit);
	assert(std::fabs(area - 860) < 0.001f); // exact duplicate coverage
	const auto count = drawn.size();
	coverage.append(tangent, emit);
	assert(drawn.size() == count + 2 && std::fabs(area - 910) < 0.001f);
	coverage.append(acute, emit);
	coverage.append(opposite, emit);
	assert(area > 910);
	std::puts("Great River junction coverage passed");
}
