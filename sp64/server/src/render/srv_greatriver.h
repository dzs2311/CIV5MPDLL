// srv_greatriver.h - procedural Great River mesh from the renderer's plot table.
//
// A Great River plot is land carrying the feature whose art tag is
// ART_DEF_FEATURE_SP_GREAT_RIVER.  Each connected component of those plots becomes one
// continuous water ribbon through the plot centres (Catmull-Rom for unbranched chains;
// branch components fall back to straight segments).  No per-direction art models.
// The bank is the terrain itself: CarveChannel lowers a narrow bed through the centres
// and leaves the surrounding land height as the bank slope.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <vector>
#include "c5r/arc/arc.h"
#include "c5r/heightfield/heightfield.h"
#include "c5r/water/water.h"
#include "srv_liveterrain_features.h"
#include "../feed/srv_feed.h"

namespace srvrender { namespace greatriver {

struct P2 { float x = 0, y = 0; };

static const char* const kFeatureType = "FEATURE_SP_GREAT_RIVER";
static const float kRibbonWidth = 10.0f;
static const float kCarveBedHalfWidth = 4.0f;
static const float kCarveOuterRadius = 6.0f;
static const float kCarveDepth = 0.8f;
static const float kRiverSurfaceDrop = 0.15f;
static const float kEndExtensionWorld = 28.0f;

inline bool IsGreatRiver(const SrvFeed::PlotRecord& r)
{
	return r.feature >= 0 && LiveTerrainFeatureType(r.feature) == kFeatureType;
}

inline uint32_t GreatRiverMaskHash(const SrvFeed::PlotRecord* recs, size_t n)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < n; ++i)
		if (IsGreatRiver(recs[i])) { h ^= static_cast<uint32_t>(i); h *= 16777619u; }
	return h;
}

inline std::vector<P2> SampleSmooth(const std::vector<P2>& pts, int steps)
{
	if (pts.size() < 3) return pts;
	std::vector<P2> out;
	const size_t n = pts.size();
	for (size_t i = 0; i + 1 < n; ++i) {
		const P2& p0 = pts[i == 0 ? i : i - 1];
		const P2& p1 = pts[i];
		const P2& p2 = pts[i + 1];
		const P2& p3 = pts[i + 2 < n ? i + 2 : n - 1];
		for (int s = 0; s < steps; ++s) {
			const float t = static_cast<float>(s) / steps;
			const float t2 = t * t, t3 = t2 * t;
			P2 r;
			r.x = 0.5f * ((2.0f * p1.x) + (-p0.x + p2.x) * t +
			              (2.0f * p0.x - 5.0f * p1.x + 4.0f * p2.x - p3.x) * t2 +
			              (-p0.x + 3.0f * p1.x - 3.0f * p2.x + p3.x) * t3);
			r.y = 0.5f * ((2.0f * p1.y) + (-p0.y + p2.y) * t +
			              (2.0f * p0.y - 5.0f * p1.y + 4.0f * p2.y - p3.y) * t2 +
			              (-p0.y + 3.0f * p1.y - 3.0f * p2.y + p3.y) * t3);
			out.push_back(r);
		}
	}
	out.push_back(pts.back());
	return out;
}

inline float RiverTerrainZ(const c5r::heightfield::HeightGrid& g, const P2& p)
{
	const int c = static_cast<int>(std::lround((p.x + g.ox) / g.sx));
	const int r = static_cast<int>(std::lround((p.y + g.oy) / g.sy));
	if (r < 0 || r >= static_cast<int>(g.samplesY)) return g.waterZ;
	int cx = c;
	if (g.wrapX)
	{
		const int n = static_cast<int>(g.samplesX);
		cx = ((cx % n) + n) % n;
	}
	if (cx < 0 || cx >= static_cast<int>(g.samplesX)) return g.waterZ;
	return c5r::heightfield::heightAtSample(g, cx, r);
}

inline void AppendRibbon(c5r::water::Mesh& m, const std::vector<P2>& path, float halfWidth,
                         const std::vector<float>& zs)
{
	if (path.size() < 2 || path.size() != zs.size()) return;
	const uint32_t baseVertex = static_cast<uint32_t>(m.vb.size() / 32);
	const size_t n = path.size();
	for (size_t i = 0; i < n; ++i) {
		const P2& p = path[i];
		const float z = zs[i];
		const P2& a = path[i == 0 ? i : i - 1];
		const P2& b = path[i + 1 == n ? i : i + 1];
		float tx = b.x - a.x, ty = b.y - a.y;
		const float l = std::sqrt(tx * tx + ty * ty);
		if (l > 1e-6f) { tx /= l; ty /= l; } else { tx = 1; ty = 0; }
		const float nx = -ty, ny = tx;
		const P2 left{p.x + nx * halfWidth, p.y + ny * halfWidth};
		const P2 right{p.x - nx * halfWidth, p.y - ny * halfWidth};
		for (int side = 0; side < 2; ++side) {
			const P2& q = side == 0 ? left : right;
			const float vtx[8] = {q.x, q.y, z, q.x / 64.0f, q.y / 64.0f,
			                     side == 0 ? 0.0f : 1.0f, 0.5f, 0.0f};
			const uint8_t* bytes = reinterpret_cast<const uint8_t*>(vtx);
			m.vb.insert(m.vb.end(), bytes, bytes + sizeof(vtx));
		}
	}
	for (size_t i = 0; i + 1 < n; ++i) {
		const uint32_t l0 = baseVertex + static_cast<uint32_t>(i * 2), r0 = l0 + 1;
		const uint32_t l1 = l0 + 2, r1 = l0 + 3;
		const uint32_t tri[6] = {l0, r0, r1, l0, r1, l1};
		const uint8_t* bytes = reinterpret_cast<const uint8_t*>(tri);
		m.ib.insert(m.ib.end(), bytes, bytes + sizeof(tri));
	}
}

// recs: the feed's plot table (n = w*h), g: the height field (for the world placement).
// out: one mesh (one triangle-list draw, pass 4); cleared when there is no Great River.
inline void BuildMesh(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                      const c5r::heightfield::HeightGrid& g, c5r::water::Mesh& out)
{
	out = c5r::water::Mesh();
	if (!recs || w == 0 || h == 0 || n != static_cast<size_t>(w) * h || g.h.empty()) return;
	const int32_t ml = static_cast<int32_t>(c5r::heightfield::marginLeft(g.wrapX));
	auto axialOf = [ml](int32_t x, int32_t y, int32_t& q, int32_t& r) {
		const int32_t gx = x + ml, gy = y + 2;
		q = gx - (gy >> 1);
		r = gy;
	};
	auto plotOfAxial = [ml](int32_t q, int32_t r, int32_t& x, int32_t& y) {
		const int32_t gx = q + (r >> 1), gy = r;
		x = gx - ml;
		y = gy - 2;
	};
	std::vector<P2> centre(n);
	std::vector<uint8_t> great(n, 0), seen(n, 0);
	bool any = false;
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			float p[2];
			c5r::arc::plotToWorldXY(g, static_cast<int32_t>(x) + ml, static_cast<int32_t>(y) + 2, p);
			centre[i] = {p[0], p[1]};
			if (IsGreatRiver(recs[i])) { great[i] = 1; any = true; }
		}
	}
	if (!any) return;

	std::vector<int32_t> adj(n * 6, -1);
	std::vector<uint8_t> degree(n, 0);
	static const int dq[6] = {1, 1, 0, -1, -1, 0};
	static const int dr[6] = {0, -1, -1, 0, 1, 1};
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			if (!great[i]) continue;
			int32_t q, r;
			axialOf(static_cast<int32_t>(x), static_cast<int32_t>(y), q, r);
			for (int d = 0; d < 6; ++d) {
				int32_t nx, ny;
				plotOfAxial(q + dq[d], r + dr[d], nx, ny);
				if (nx < 0 || ny < 0 || nx >= static_cast<int32_t>(w) || ny >= static_cast<int32_t>(h)) continue;
				const size_t j = static_cast<size_t>(ny) * w + static_cast<size_t>(nx);
				if (great[j]) {
					adj[i * 6 + d] = static_cast<int32_t>(j);
					++degree[i];
				}
			}
		}
	}

	out.stride = 32;
	out.indexFormat = DXGI_FORMAT_R32_UINT;
	const float half = kRibbonWidth * 0.5f;
	bool anyDraw = false;

	// Components: unbranched ones become one smooth chain (or a loop); branched ones are
	// drawn edge by edge for now (their join nodes overlap at the tile centre).
	for (size_t start = 0; start < n; ++start) {
		if (!great[start] || seen[start]) continue;
		std::vector<size_t> comp;
		std::vector<size_t> stack(1, start);
		seen[start] = 1;
		bool branched = false;
		while (!stack.empty()) {
			const size_t cur = stack.back();
			stack.pop_back();
			comp.push_back(cur);
			if (degree[cur] > 2) branched = true;
			for (int d = 0; d < 6; ++d) {
				const int32_t j = adj[cur * 6 + d];
				if (j < 0) continue;
				const size_t k = static_cast<size_t>(j);
				if (!seen[k]) { seen[k] = 1; stack.push_back(k); }
			}
		}
		if (comp.size() < 2) continue;
		if (branched) {
			for (const size_t i : comp) {
				for (int d = 0; d < 6; ++d) {
					const int32_t j = adj[i * 6 + d];
					if (j < 0 || static_cast<size_t>(j) <= i) continue;
					const std::vector<P2> seg = {centre[i], centre[static_cast<size_t>(j)]};
					const std::vector<float> zs = {
						RiverTerrainZ(g, centre[i]) - kRiverSurfaceDrop,
						RiverTerrainZ(g, centre[static_cast<size_t>(j)]) - kRiverSurfaceDrop};
					AppendRibbon(out, seg, half, zs);
					anyDraw = true;
				}
			}
			// Extend the leaf ends towards the tile edge instead of stopping in the
			// middle of a tile with a flat cap.
			for (const size_t i : comp) {
				if (degree[i] != 1) continue;
				int32_t j = -1;
				for (int d = 0; d < 6; ++d)
					if (adj[i * 6 + d] >= 0) { j = adj[i * 6 + d]; break; }
				if (j < 0) continue;
				float dx = centre[i].x - centre[static_cast<size_t>(j)].x;
				float dy = centre[i].y - centre[static_cast<size_t>(j)].y;
				const float l = std::sqrt(dx * dx + dy * dy);
				if (l <= 1e-6f) continue;
				dx /= l; dy /= l;
				const std::vector<P2> ext = {centre[i],
					{centre[i].x + dx * kEndExtensionWorld, centre[i].y + dy * kEndExtensionWorld}};
				const std::vector<float> zs = {
					RiverTerrainZ(g, ext[0]) - kRiverSurfaceDrop,
					RiverTerrainZ(g, ext[1]) - kRiverSurfaceDrop};
				AppendRibbon(out, ext, half, zs);
				anyDraw = true;
			}
			continue;
		}
		// unbranched: order the chain; a loop starts anywhere, otherwise at a degree-1 end.
		size_t cur = comp.front();
		for (const size_t i : comp) if (degree[i] == 1) { cur = i; break; }
		std::vector<P2> pts;
		std::vector<size_t> order;
		std::vector<uint8_t> used(n, 0);
		size_t prev = static_cast<size_t>(-1);
		for (size_t step = 0; step <= comp.size(); ++step) {
			pts.push_back(centre[cur]);
			order.push_back(cur);
			used[cur] = 1;
			size_t next = static_cast<size_t>(-1);
			for (int d = 0; d < 6; ++d) {
				const int32_t j = adj[cur * 6 + d];
				if (j < 0) continue;
				const size_t k = static_cast<size_t>(j);
				if (k == prev || used[k]) continue;
				next = k;
				break;
			}
			if (next == static_cast<size_t>(-1)) break;
			prev = cur;
			cur = next;
		}
		if (order.size() >= 2) {
			if (degree[order.front()] == 1) {
				float dx = centre[order.front()].x - centre[order[1]].x;
				float dy = centre[order.front()].y - centre[order[1]].y;
				const float l = std::sqrt(dx * dx + dy * dy);
				if (l > 1e-6f) {
					dx /= l; dy /= l;
					const P2 end{centre[order.front()].x + dx * kEndExtensionWorld,
					             centre[order.front()].y + dy * kEndExtensionWorld};
					pts.insert(pts.begin(), end);
				}
			}
			if (degree[order.back()] == 1) {
				const size_t n1 = order.size();
				float dx = centre[order.back()].x - centre[order[n1 - 2]].x;
				float dy = centre[order.back()].y - centre[order[n1 - 2]].y;
				const float l = std::sqrt(dx * dx + dy * dy);
				if (l > 1e-6f) {
					dx /= l; dy /= l;
					pts.push_back({centre[order.back()].x + dx * kEndExtensionWorld,
					               centre[order.back()].y + dy * kEndExtensionWorld});
				}
			}
		}
		if (pts.size() >= 2) {
			const std::vector<P2> smooth = SampleSmooth(pts, 8);
			std::vector<float> zs;
			zs.reserve(smooth.size());
			for (const P2& p : smooth) zs.push_back(RiverTerrainZ(g, p) - kRiverSurfaceDrop);
			AppendRibbon(out, smooth, half, zs);
			anyDraw = true;
		}
	}
	if (anyDraw) {
		c5r::water::Mesh::Draw d;
		d.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
		d.indexCount = static_cast<uint32_t>(out.ib.size() / 4);
		d.pass = 4;
		out.draws.push_back(d);
	}
}

// Carves a narrow river channel through the centres of the Great River plots.
// The water level follows the original terrain height along the centreline (a
// reach is not put at sea level); the bed is kCarveDepth below it and rises
// smoothly back to the original terrain at kCarveOuterRadius. Only heights are
// lowered; the land material and the surrounding terrain stay as generated.
// Returns true when at least one height sample changed.
inline bool CarveChannel(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                         c5r::heightfield::HeightGrid& g)
{
	if (!recs || w == 0 || h == 0 || n != static_cast<size_t>(w) * h || g.h.empty() ||
	    g.samplesX == 0 || g.samplesY == 0 || g.sx <= 0.0f || g.sy <= 0.0f || g.sz <= 0.0f)
		return false;
	const int32_t ml = static_cast<int32_t>(c5r::heightfield::marginLeft(g.wrapX));
	auto axialOf = [ml](int32_t x, int32_t y, int32_t& q, int32_t& r) {
		const int32_t gx = x + ml, gy = y + 2;
		q = gx - (gy >> 1);
		r = gy;
	};
	auto plotOfAxial = [ml](int32_t q, int32_t r, int32_t& x, int32_t& y) {
		const int32_t gx = q + (r >> 1), gy = r;
		x = gx - ml;
		y = gy - 2;
	};
	std::vector<P2> centre(n);
	std::vector<float> centreZ(n, g.waterZ);
	std::vector<uint8_t> great(n, 0);
	bool any = false;
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			float p[2];
			c5r::arc::plotToWorldXY(g, static_cast<int32_t>(x) + ml, static_cast<int32_t>(y) + 2, p);
			centre[i] = {p[0], p[1]};
			if (IsGreatRiver(recs[i])) { great[i] = 1; any = true; centreZ[i] = RiverTerrainZ(g, centre[i]); }
		}
	}
	if (!any) return false;

	struct Seg { P2 a, b; float za, zb; };
	std::vector<Seg> segs;
	std::vector<uint8_t> degree(n, 0);
	static const int dq[6] = {1, 1, 0, -1, -1, 0};
	static const int dr[6] = {0, -1, -1, 0, 1, 1};
	float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			if (!great[i]) continue;
			int32_t q, r;
			axialOf(static_cast<int32_t>(x), static_cast<int32_t>(y), q, r);
			for (int d = 0; d < 6; ++d) {
				int32_t nx, ny;
				plotOfAxial(q + dq[d], r + dr[d], nx, ny);
				if (nx < 0 || ny < 0 || nx >= static_cast<int32_t>(w) || ny >= static_cast<int32_t>(h)) continue;
				const size_t j = static_cast<size_t>(ny) * w + static_cast<size_t>(nx);
				if (!great[j] || j <= i) continue;
				segs.push_back({centre[i], centre[j], centreZ[i], centreZ[j]});
				++degree[i];
				++degree[j];
				minx = (std::min)(minx, (std::min)(centre[i].x, centre[j].x));
				maxx = (std::max)(maxx, (std::max)(centre[i].x, centre[j].x));
				miny = (std::min)(miny, (std::min)(centre[i].y, centre[j].y));
				maxy = (std::max)(maxy, (std::max)(centre[i].y, centre[j].y));
			}
		}
	}
	// Extend leaf ends towards the hex edge, matching BuildMesh.
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			if (!great[i] || degree[i] != 1) continue;
			int32_t q, r, j = -1;
			axialOf(static_cast<int32_t>(x), static_cast<int32_t>(y), q, r);
			for (int d = 0; d < 6; ++d) {
				int32_t nx, ny;
				plotOfAxial(q + dq[d], r + dr[d], nx, ny);
				if (nx < 0 || ny < 0 || nx >= static_cast<int32_t>(w) || ny >= static_cast<int32_t>(h)) continue;
				const size_t k = static_cast<size_t>(ny) * w + static_cast<size_t>(nx);
				if (great[k]) { j = static_cast<int32_t>(k); break; }
			}
			if (j < 0) continue;
			float dx = centre[i].x - centre[static_cast<size_t>(j)].x;
			float dy = centre[i].y - centre[static_cast<size_t>(j)].y;
			const float l = std::sqrt(dx * dx + dy * dy);
			if (l <= 1e-6f) continue;
			dx /= l; dy /= l;
			const P2 e{centre[i].x + dx * kEndExtensionWorld, centre[i].y + dy * kEndExtensionWorld};
			segs.push_back({centre[i], e, centreZ[i], centreZ[i]});
			minx = (std::min)(minx, (std::min)(centre[i].x, e.x));
			maxx = (std::max)(maxx, (std::max)(centre[i].x, e.x));
			miny = (std::min)(miny, (std::min)(centre[i].y, e.y));
			maxy = (std::max)(maxy, (std::max)(centre[i].y, e.y));
		}
	}
	if (segs.empty()) return false;
	minx -= kCarveOuterRadius; maxx += kCarveOuterRadius;
	miny -= kCarveOuterRadius; maxy += kCarveOuterRadius;
	const int c0 = std::max(0, static_cast<int>(std::floor((minx + g.ox) / g.sx)) - 1);
	const int c1 = std::min(static_cast<int>(g.samplesX) - 1, static_cast<int>(std::ceil((maxx + g.ox) / g.sx)) + 1);
	const int r0 = std::max(0, static_cast<int>(std::floor((miny + g.oy) / g.sy)) - 1);
	const int r1 = std::min(static_cast<int>(g.samplesY) - 1, static_cast<int>(std::ceil((maxy + g.oy) / g.sy)) + 1);
	bool changed = false;
	for (int r = r0; r <= r1; ++r) {
		const float py = r * g.sy - g.oy;
		for (int c = c0; c <= c1; ++c) {
			const float px = c * g.sx - g.ox;
			float dmin2 = 1e30f;
			size_t bestSeg = 0;
			float bestT = 0.0f;
			for (size_t si = 0; si < segs.size(); ++si) {
				const Seg& s = segs[si];
				const float dx = s.b.x - s.a.x, dy = s.b.y - s.a.y;
				const float dd = dx * dx + dy * dy;
				float t = dd > 1e-9f ? ((px - s.a.x) * dx + (py - s.a.y) * dy) / dd : 0.0f;
				t = std::min(1.0f, std::max(0.0f, t));
				const float ex = s.a.x + t * dx - px, ey = s.a.y + t * dy - py;
				const float d2 = ex * ex + ey * ey;
				if (d2 < dmin2) { dmin2 = d2; bestSeg = si; bestT = t; }
			}
			if (dmin2 > kCarveOuterRadius * kCarveOuterRadius) continue;
			const float d = std::sqrt(dmin2);
			uint16_t& hv = g.h[static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c)];
			const float origZ = hv * g.sz / 255.0f;
			const Seg& bs = segs[bestSeg];
			const float waterZ = bs.za + (bs.zb - bs.za) * bestT;
			const float bedZ = waterZ - kCarveDepth;
			if (origZ <= bedZ + 0.05f) continue;
			float z = bedZ;
			if (d > kCarveBedHalfWidth) {
				float t = (d - kCarveBedHalfWidth) / (kCarveOuterRadius - kCarveBedHalfWidth);
				t = std::min(1.0f, std::max(0.0f, t));
				z = bedZ + (origZ - bedZ) * (t * t * (3.0f - 2.0f * t));
			}
			const long nh = static_cast<long>(z * 255.0f / g.sz + 0.5f);
			const uint16_t nv = static_cast<uint16_t>(nh < 0 ? 0 : (nh > 65535 ? 65535 : nh));
			if (nv < hv) { hv = nv; changed = true; }
		}
	}
	return changed;
}

}} // namespace srvrender::greatriver
