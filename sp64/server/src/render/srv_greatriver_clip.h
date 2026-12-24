#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

namespace srvrender { namespace greatriver { namespace junction {

// Stock water layout; clip in XY and interpolate Z and both UVs.
using Vertex = std::array<float, 8>;
using Triangle = std::array<Vertex, 3>;
using Polygon = std::vector<Vertex>;

// Local endpoint blend: keep the stock alpha atlas out of its endcap columns
// until the last few world units, regardless of the length of the river.
inline float endBlend(float distance, float fadeLength)
{
	const float t = (std::max)(0.0f, (std::min)(1.0f, 1.0f - distance / fadeLength));
	return t * t * (3.0f - 2.0f * t);
}

inline float side(const Vertex& a, const Vertex& b, const Vertex& p)
{
	return (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]);
}

inline float area2(const Polygon& p)
{
	float area = 0;
	for (size_t i = 2; i < p.size(); ++i) area += side(p[0], p[i - 1], p[i]);
	return area;
}

// Only the inside remainder is passed to the next edge, so outside pieces
// are disjoint. Mere contact leaves the original polygon unchanged.
inline bool subtract(const Polygon& p, const Triangle& clip, std::vector<Polygon>& result)
{
	constexpr float eps = 1e-5f;
	const float a = side(clip[0], clip[1], clip[2]);
	if (std::fabs(a) <= eps) return false;
	const float winding = a > 0 ? 1.0f : -1.0f;
	Polygon remainder = p;
	std::array<Polygon, 3> pieces;
	for (size_t j = 0; j < 3; ++j) {
		Polygon next;
		for (size_t i = 0; i < remainder.size(); ++i) {
			const Vertex& v = remainder[i];
			const Vertex& w = remainder[(i + 1) % remainder.size()];
			const float d = winding * side(clip[j], clip[(j + 1) % 3], v);
			const float e = winding * side(clip[j], clip[(j + 1) % 3], w);
			if (d >= 0) next.push_back(v);
			if (d <= 0) pieces[j].push_back(v);
			if ((d > 0 && e < 0) || (d < 0 && e > 0)) {
				const float t = d / (d - e);
				Vertex cut;
				for (size_t k = 0; k < cut.size(); ++k) cut[k] = v[k] + (w[k] - v[k]) * t;
				next.push_back(cut);
				pieces[j].push_back(cut);
			}
		}
		if (std::fabs(area2(next)) <= eps) return false;
		remainder.swap(next);
	}
	for (auto& piece : pieces)
		if (std::fabs(area2(piece)) > eps) result.push_back(std::move(piece));
	return true;
}

// Insert one ribbon at a time in visual priority order. Each ribbon clips
// against earlier ribbons only, not the neighbouring triangles of itself.
class Coverage {
	struct Bounds {
		float x0, x1, y0, y1;
		explicit Bounds(const Triangle& t)
			: x0((std::min)({t[0][0], t[1][0], t[2][0]})), x1((std::max)({t[0][0], t[1][0], t[2][0]})),
			  y0((std::min)({t[0][1], t[1][1], t[2][1]})), y1((std::max)({t[0][1], t[1][1], t[2][1]})) {}
		bool overlaps(const Bounds& b) const { return x0 < b.x1 && b.x0 < x1 && y0 < b.y1 && b.y0 < y1; }
	};
	static int cell(float x) { return static_cast<int>(std::floor(x / 32.0f)); }
	std::vector<Triangle> previous_;
	std::map<std::pair<int, int>, std::vector<size_t>> cells_;

public:
	template <class Emit>
	void append(const std::vector<Triangle>& ribbon, Emit emit)
	{
		std::vector<size_t> candidates;
		for (const auto& tri : ribbon) {
			if (std::fabs(side(tri[0], tri[1], tri[2])) <= 1e-5f) continue;
			const Bounds b(tri);
			candidates.clear();
			for (int y = cell(b.y0); y <= cell(b.y1); ++y)
				for (int x = cell(b.x0); x <= cell(b.x1); ++x) {
					const auto it = cells_.find({x, y});
					if (it != cells_.end()) candidates.insert(candidates.end(), it->second.begin(), it->second.end());
				}
			std::sort(candidates.begin(), candidates.end());
			candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
			std::vector<Polygon> pieces{Polygon(tri.begin(), tri.end())};
			for (size_t id : candidates) {
				const auto& clip = previous_[id];
				if (!b.overlaps(Bounds(clip))) continue;
				std::vector<Polygon> next;
				for (auto& p : pieces)
					if (!subtract(p, clip, next)) next.push_back(std::move(p));
				pieces.swap(next);
				if (pieces.empty()) break;
			}
			for (const auto& p : pieces)
				for (size_t i = 2; i < p.size(); ++i)
					if (std::fabs(side(p[0], p[i - 1], p[i])) > 1e-5f)
						emit(Triangle{p[0], p[i - 1], p[i]});
		}
		// Original triangle footprints represent the same union as the clipped
		// output and avoid indexing the extra triangles introduced by clipping.
		for (const auto& tri : ribbon) {
			const Bounds b(tri);
			for (int y = cell(b.y0); y <= cell(b.y1); ++y)
				for (int x = cell(b.x0); x <= cell(b.x1); ++x)
					cells_[{x, y}].push_back(previous_.size());
			previous_.push_back(tri);
		}
	}
};

}}}
