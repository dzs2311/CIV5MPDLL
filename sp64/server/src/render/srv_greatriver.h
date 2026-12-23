// srv_greatriver.h - procedural Great River geometry from the renderer's plot table.
//
// A Great River plot is land carrying the feature whose art tag is
// ART_DEF_FEATURE_SP_GREAT_RIVER.  Each connected component of those plots becomes one
// continuous centre path (Catmull-Rom for unbranched chains; branch components fall back
// to straight segments).  The same path drives the water ribbon, the terrain channel
// and the bank decal layout, so all three agree at bends.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "c5r/arc/arc.h"
#include "c5r/heightfield/heightfield.h"
#include "c5r/water/water.h"
#include "srv_liveterrain_features.h"
#include "../feed/srv_feed.h"

namespace srvrender { namespace greatriver {

struct P2 { float x = 0, y = 0; };
struct RiverPath {
	std::vector<P2> pts;
	std::vector<float> scale;   // per-point width factor (1 = full Great River width)
	bool bankDecal = true;      // false for narrow tributary connectors
};

static const char* const kFeatureType = "FEATURE_SP_GREAT_RIVER";
static const float kRibbonWidth = 16.0f;
static const float kRibbonHalfWidth = 8.0f;
static const float kCarveBedHalfWidth = 5.5f;
static const float kCarveOuterRadius = 14.0f;
static const float kCarveDepth = 0.40f;
static const float kRiverSurfaceDrop = 0.06f;
static const float kEndExtensionWorld = 28.0f;
// At an upstream connector to the original thin river the channel narrows
// from the full Great River width to this fraction of it.
static const float kUpstreamTipScale = 0.30f;
// Keep the mouth at river width for now: flaring at the coast made a
// trapezoidal water plate where the river met the sea/lake.
static const float kMouthFlareScale = 1.0f;
static const float kUpstreamPrevScale = 0.78f;
static const float kUpstreamLeafScale = 0.50f;
// A tributary connector branches off the main river edge and stays narrow.
static const float kConnectorStartScale = 0.34f;
static const float kConnectorEndScale = 0.28f;
static const float kConnectorMaxDist = 100.0f;   // world units from the main centreline
static const float kConnectorMinSeparation = 45.0f; // keep one connector per thin-river stub
static const float kUpstreamTaperStop = 28.0f;   // taper completes before the hex edge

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

inline RiverPath SampleSmooth(const std::vector<P2>& pts, const std::vector<float>& scales, int steps)
{
	RiverPath out;
	if (pts.size() < 2) return out;
	if (pts.size() < 3) {
		out.pts = pts;
		out.scale = scales.size() == pts.size() ? scales : std::vector<float>(pts.size(), 1.0f);
		return out;
	}
	const size_t n = pts.size();
	const bool haveScale = scales.size() == n;
	auto scaleAt = [&](size_t i) { return haveScale ? scales[i] : 1.0f; };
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
			out.pts.push_back(r);
			const float ts = t * t * (3.0f - 2.0f * t);
			out.scale.push_back(scaleAt(i) + (scaleAt(i + 1) - scaleAt(i)) * ts);
		}
	}
	out.pts.push_back(pts.back());
	out.scale.push_back(scaleAt(n - 1));
	return out;
}

// Corner cutting (Chaikin) on the control polyline produces the broader,
// natural meanders a wide river needs instead of the tight tile-centre turns.
// Endpoints stay fixed so mouth/continuation connections are preserved.
inline void Chaikin(const std::vector<P2>& pts, const std::vector<float>& scales, int iterations,
                    std::vector<P2>& outPts, std::vector<float>& outScales)
{
	outPts = pts;
	outScales = scales.size() == pts.size() ? scales : std::vector<float>(pts.size(), 1.0f);
	for (int it = 0; it < iterations && outPts.size() >= 2; ++it) {
		std::vector<P2> np;
		std::vector<float> ns;
		const size_t n = outPts.size();
		np.reserve(n * 2);
		ns.reserve(n * 2);
		np.push_back(outPts.front());
		ns.push_back(outScales.front());
		for (size_t i = 0; i + 1 < n; ++i) {
			const P2& a = outPts[i];
			const P2& b = outPts[i + 1];
			const float sa = outScales[i], sb = outScales[i + 1];
			np.push_back({a.x * 0.75f + b.x * 0.25f, a.y * 0.75f + b.y * 0.25f});
			ns.push_back(sa + (sb - sa) * 0.25f);
			np.push_back({a.x * 0.25f + b.x * 0.75f, a.y * 0.25f + b.y * 0.75f});
			ns.push_back(sa + (sb - sa) * 0.75f);
		}
		np.push_back(outPts.back());
		ns.push_back(outScales.back());
		outPts = std::move(np);
		outScales = std::move(ns);
	}
}

inline float RiverTerrainZ(const c5r::heightfield::HeightGrid& g, const P2& p)
{
	const int c = static_cast<int>(std::lround((p.x + g.ox) / g.sx));
	const int r = static_cast<int>(std::lround((p.y + g.oy) / g.sy));
	if (r < 0 || r >= static_cast<int>(g.samplesY)) return g.waterZ;
	int cx = c;
	if (g.wrapX) {
		const int n = static_cast<int>(g.samplesX);
		cx = ((cx % n) + n) % n;
	}
	if (cx < 0 || cx >= static_cast<int>(g.samplesX)) return g.waterZ;
	return c5r::heightfield::heightAtSample(g, cx, r);
}

// The river surface: follow the local ground on land, but never dive below
// the map's water level (the mouth extension reaches into a water tile, where
// the height field holds the sea bed, not the sea surface).
inline float RiverSurfaceZ(const c5r::heightfield::HeightGrid& g, const P2& p)
{
	const float z = RiverTerrainZ(g, p);
	return (std::max)(z, g.waterZ) - kRiverSurfaceDrop;
}

inline void AppendRibbon(c5r::water::Mesh& m, const RiverPath& rp, float halfWidth,
                         const std::vector<float>& zs)
{
	const std::vector<P2>& path = rp.pts;
	if (path.size() < 2 || path.size() != zs.size()) return;
	const uint32_t baseVertex = static_cast<uint32_t>(m.vb.size() / 32);
	const size_t n = path.size();
	for (size_t i = 0; i < n; ++i) {
		const P2& p = path[i];
		const float z = zs[i];
		const float sc = i < rp.scale.size() ? rp.scale[i] : 1.0f;
		const float hw = halfWidth * sc;
		const P2& a = path[i == 0 ? i : i - 1];
		const P2& b = path[i + 1 == n ? i : i + 1];
		float tx = b.x - a.x, ty = b.y - a.y;
		const float l = std::sqrt(tx * tx + ty * ty);
		if (l > 1e-6f) { tx /= l; ty /= l; } else { tx = 1; ty = 0; }
		const float nx = -ty, ny = tx;
		const P2 left{p.x + nx * hw, p.y + ny * hw};
		const P2 right{p.x - nx * hw, p.y - ny * hw};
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

// One or more centre paths in world sample coordinates:
//  - an unbranched component is one Catmull-Rom curve through its tile centres,
//    with both leaf ends extended towards the hex edge;
//  - a branch component becomes one straight two-point path per edge plus a leaf
//    extension (the generator avoids branches for now, so this is a fallback).
inline void BuildPaths(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                       const c5r::heightfield::HeightGrid& g, std::vector<RiverPath>& paths)
{
	paths.clear();
	if (!recs || w == 0 || h == 0 || n != static_cast<size_t>(w) * h || g.h.empty()) return;
	// The height field's hexToWorld already carries the map's row offset for its
	// margin rows, and plotToWorldXY expects the DLL's plot coordinates directly.
	// Do not add marginLeft or the two margin rows here: doing so shifted the
	// whole river two plots away from the plots that actually carry the feature.
	std::vector<P2> centre(n);
	std::vector<uint8_t> great(n, 0), seen(n, 0);
	bool any = false;
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			float p[2];
			c5r::arc::plotToWorldXY(g, static_cast<int32_t>(x), static_cast<int32_t>(y), p);
			centre[i] = {p[0], p[1]};
			if (IsGreatRiver(recs[i])) { great[i] = 1; any = true; }
		}
	}
	if (!any) return;

	std::vector<int32_t> adj(n * 6, -1);
	std::vector<uint8_t> degree(n, 0);
	static const int dq[6] = {1, 1, 0, -1, -1, 0};
	static const int dr[6] = {0, -1, -1, 0, 1, 1};
	auto plotNeighbour = [&](size_t idx, int d, size_t& out) -> bool {
		const int32_t x = static_cast<int32_t>(idx % w);
		const int32_t y = static_cast<int32_t>(idx / w);
		const int32_t q = x - (y >> 1);
		const int32_t nr = y + dr[d];
		if (nr < 0 || nr >= static_cast<int32_t>(h)) return false;
		int32_t nx = q + dq[d] + (nr >> 1);
		if (g.wrapX) nx = ((nx % static_cast<int32_t>(w)) + static_cast<int32_t>(w)) % static_cast<int32_t>(w);
		else if (nx < 0 || nx >= static_cast<int32_t>(w)) return false;
		out = static_cast<size_t>(nr) * w + static_cast<size_t>(nx);
		return true;
	};
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			if (!great[i]) continue;
			for (int d = 0; d < 6; ++d) {
				size_t j;
				if (!plotNeighbour(i, d, j) || !great[j]) continue;
				adj[i * 6 + d] = static_cast<int32_t>(j);
				++degree[i];
			}
		}
	}

	// The end of a chain meets either the sea/lake at the mouth or the original
	// thin river upstream. Pick the outward direction towards such a neighbour
	// so the centre channel overlaps the continuation instead of ending in a
	// flat cut along the last chain direction.
	const float wrapW = c5r::arc::worldWidth(g);
	auto wrapDelta = [&](float dx) {
		if (g.wrapX && wrapW > 0.0f) {
			if (dx > wrapW * 0.5f) dx -= wrapW;
			else if (dx < -wrapW * 0.5f) dx += wrapW;
		}
		return dx;
	};
	auto leafExtension = [&](size_t leaf, size_t prev, bool& waterEnd) -> P2 {
		const P2& a = centre[prev];
		const P2& b = centre[leaf];
		float ox = wrapDelta(b.x - a.x), oy = b.y - a.y;
		const float ol = std::sqrt(ox * ox + oy * oy);
		if (ol > 1e-6f) { ox /= ol; oy /= ol; } else { ox = 1.0f; oy = 0.0f; }
		bool haveWater = false, haveRiver = false, haveRiverEdge = false;
		float bestWaterDot = -2.0f, bestRiverDot = -2.0f, bestRiverEdgeDot = -2.0f;
		float bestWaterDist = 0.0f, bestRiverDist = 0.0f;
		P2 waterDir{ox, oy}, riverDir{ox, oy};
		P2 riverEdgeEnd{b.x, b.y};
		for (int d = 0; d < 6; ++d) {
			size_t j;
			if (!plotNeighbour(leaf, d, j) || great[j]) continue;
			const P2& c = centre[j];
			float dx = wrapDelta(c.x - b.x), dy = c.y - b.y;
			const float l = std::sqrt(dx * dx + dy * dy);
			if (l <= 1e-6f) continue;
			const float dot = (dx * ox + dy * oy) / l;
			const float ux = dx / l, uy = dy / l;
			const SrvFeed::PlotRecord& r = recs[j];
			if (r.plotType == 3) {
				if (!haveWater || dot > bestWaterDot) {
					haveWater = true; bestWaterDot = dot; bestWaterDist = l;
					waterDir = {ux, uy};
				}
			} else {
				if ((r.flags & 1) != 0) {
				if (!haveRiver || dot > bestRiverDot) {
					haveRiver = true; bestRiverDot = dot; bestRiverDist = l;
					riverDir = {ux, uy};
				}
				}
				// A neighbour can carry the continuing thin river on one of its
				// edges. Aim at that edge's midpoint (midpoint of the two plot
				// centres) rather than the neighbour's centre: the thin river
				// itself runs along the edge, not through the plot centre.
				if ((r.known & SrvFeed::kPlotKnownRiverEdges) != 0) {
					for (int e = 0; e < 6; ++e) {
						size_t k;
						if (!plotNeighbour(j, e, k)) continue;
						const SrvFeed::PlotRecord& rk = recs[k];
						bool edgeRiver = false;
						if (e == 0) edgeRiver = (r.riverEdges & 1) != 0;        // east edge
						else if (e == 1) edgeRiver = (r.riverEdges & 2) != 0;   // south-east edge
						else if (e == 2) edgeRiver = (r.riverEdges & 4) != 0;   // south-west edge
						else if (e == 3) edgeRiver = (rk.known & SrvFeed::kPlotKnownRiverEdges) && (rk.riverEdges & 1) != 0;
						else if (e == 4) edgeRiver = (rk.known & SrvFeed::kPlotKnownRiverEdges) && (rk.riverEdges & 2) != 0;
						else edgeRiver = (rk.known & SrvFeed::kPlotKnownRiverEdges) && (rk.riverEdges & 4) != 0;
						if (!edgeRiver) continue;
						float ex = wrapDelta(c.x - b.x), ey = c.y - b.y;
						float kx = wrapDelta(centre[k].x - c.x), ky = centre[k].y - c.y;
						const float mx = ex + kx * 0.5f, my = ey + ky * 0.5f;
						const float ml = std::sqrt(mx * mx + my * my);
						if (ml <= 1e-6f) continue;
						const float mdot = (mx * ox + my * oy) / ml;
						if (!haveRiverEdge || mdot > bestRiverEdgeDot) {
							haveRiverEdge = true; bestRiverEdgeDot = mdot;
							riverEdgeEnd = {b.x + mx, b.y + my};
						}
					}
				}
			}
		}
		waterEnd = haveWater;
		if (haveWater) {
			// Stop at the land/water hex edge: extending into the water left a
			// visible river-coloured plate over the sea/lake surface.
			const float len = bestWaterDist * 0.5f;
			return {b.x + waterDir.x * len, b.y + waterDir.y * len};
		}
		if (haveRiverEdge) {
			return riverEdgeEnd;
		}
		if (haveRiver) {
			const float len = bestRiverDist * 0.65f;
			return {b.x + riverDir.x * len, b.y + riverDir.y * len};
		}
		return {b.x + ox * kEndExtensionWorld, b.y + oy * kEndExtensionWorld};
	};

	// Reconnect surviving thin rivers around the converted chain: the generator
	// clears every river edge incident to a Great River plot, which cuts both the
	// upstream continuation and side tributaries. Any surviving river edge close
	// enough to the main centreline gets a narrow connector from the main river
	// edge to the edge midpoint. Leaf continuations already have their own
	// tapered connector, so one target per thin-river stub is kept.
	auto addTributaryConnectors = [&](const RiverPath& main, std::vector<RiverPath>& out) {
		struct Cand { float d2; P2 mid; size_t nearest; };
		std::vector<Cand> cands;
		if (main.pts.size() < 2) return;
		for (size_t idx = 0; idx < n; ++idx) {
			if (great[idx]) continue;
			const SrvFeed::PlotRecord& r = recs[idx];
			if (r.plotType == 3) continue;
			if ((r.known & SrvFeed::kPlotKnownRiverEdges) == 0 || r.riverEdges == 0) continue;
			for (int b = 0; b < 3; ++b) {
				if ((r.riverEdges & (1u << b)) == 0) continue;
				size_t qi;
				if (!plotNeighbour(idx, b, qi)) continue;
				if (great[qi] || recs[qi].plotType == 3) continue;
				const float dx = wrapDelta(centre[qi].x - centre[idx].x);
				const P2 mid{centre[idx].x + 0.5f * dx,
				             centre[idx].y + 0.5f * (centre[qi].y - centre[idx].y)};
				size_t bestI = 0;
				float bestD2 = 1e30f;
				for (size_t k = 0; k < main.pts.size(); ++k) {
					const float ex = wrapDelta(mid.x - main.pts[k].x);
					const float ey = mid.y - main.pts[k].y;
					const float d2 = ex * ex + ey * ey;
					if (d2 < bestD2) { bestD2 = d2; bestI = k; }
				}
				if (bestD2 > kConnectorMaxDist * kConnectorMaxDist) continue;
				cands.push_back({bestD2, mid, bestI});
			}
		}
		std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.d2 < b.d2; });
		std::vector<P2> targets;
		targets.push_back(main.pts.front());
		targets.push_back(main.pts.back());
		for (const Cand& c : cands) {
			bool tooClose = false;
			for (const P2& t : targets) {
				const float ex = wrapDelta(c.mid.x - t.x), ey = c.mid.y - t.y;
				if (ex * ex + ey * ey < kConnectorMinSeparation * kConnectorMinSeparation) { tooClose = true; break; }
			}
			if (tooClose) continue;
			const P2& p = main.pts[c.nearest];
			float dx = wrapDelta(c.mid.x - p.x), dy = c.mid.y - p.y;
			const float l = std::sqrt(dx * dx + dy * dy);
			if (l <= 1e-6f) continue;
			dx /= l; dy /= l;
			const float sc = c.nearest < main.scale.size() ? main.scale[c.nearest] : 1.0f;
			const float start = kRibbonHalfWidth * sc * 0.85f;
			P2 s{p.x + dx * start, p.y + dy * start};
			const float rx = wrapDelta(c.mid.x - s.x), ry = c.mid.y - s.y;
			if (rx * rx + ry * ry < 36.0f) continue;
			RiverPath conn;
			conn.pts = {s, c.mid};
			conn.scale = {kConnectorStartScale, kConnectorEndScale};
			conn.bankDecal = false;
			out.push_back(std::move(conn));
			targets.push_back(c.mid);
		}
	};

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
					RiverPath pr;
					pr.pts = {centre[i], centre[static_cast<size_t>(j)]};
					pr.scale = {1.0f, 1.0f};
					paths.push_back(std::move(pr));
				}
			}
			for (const size_t i : comp) {
				if (degree[i] != 1) continue;
				int32_t j = -1;
				for (int d = 0; d < 6; ++d)
					if (adj[i * 6 + d] >= 0) { j = adj[i * 6 + d]; break; }
				if (j < 0) continue;
				bool waterEnd = false;
				const P2 e = leafExtension(i, static_cast<size_t>(j), waterEnd);
				RiverPath pr;
				pr.pts = {centre[i], e};
				pr.scale = {1.0f, waterEnd ? kMouthFlareScale : kUpstreamTipScale};
				paths.push_back(std::move(pr));
			}
			continue;
		}
		// Unbranched: order the chain, then extend both leaf ends towards the hex edge.
		size_t cur = comp.front();
		for (const size_t i : comp) if (degree[i] == 1) { cur = i; break; }
		std::vector<P2> pts;
		std::vector<float> pscale;
		std::vector<size_t> order;
		std::vector<uint8_t> used(n, 0);
		size_t prev = static_cast<size_t>(-1);
		for (size_t step = 0; step <= comp.size(); ++step) {
			pts.push_back(centre[cur]);
			pscale.push_back(1.0f);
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
				bool waterEnd = false;
				const P2 e = leafExtension(order.front(), order[1], waterEnd);
				const P2& leaf = centre[order.front()];
				const float dx = wrapDelta(e.x - leaf.x), dy = e.y - leaf.y;
				const float l = std::sqrt(dx * dx + dy * dy);
				if (!waterEnd) {
					pscale[0] = kUpstreamLeafScale;
					if (pscale.size() >= 2) pscale[1] = kUpstreamPrevScale;
				}
				if (!waterEnd && l > kUpstreamTaperStop + 4.0f) {
					// Taper within the Great River tile, then continue narrow to
					// the thin river instead of cutting a wide wedge into the
					// neighbouring tile.
					const P2 mid{leaf.x + dx / l * kUpstreamTaperStop, leaf.y + dy / l * kUpstreamTaperStop};
					pts.insert(pts.begin(), mid);
					pscale.insert(pscale.begin(), kUpstreamTipScale);
					pts.insert(pts.begin(), e);
					pscale.insert(pscale.begin(), kUpstreamTipScale);
				} else {
					pts.insert(pts.begin(), e);
					pscale.insert(pscale.begin(), waterEnd ? kMouthFlareScale : kUpstreamTipScale);
				}
			}
			if (degree[order.back()] == 1) {
				const size_t n1 = order.size();
				bool waterEnd = false;
				const P2 e = leafExtension(order.back(), order[n1 - 2], waterEnd);
				const P2& leaf = centre[order.back()];
				const float dx = wrapDelta(e.x - leaf.x), dy = e.y - leaf.y;
				const float l = std::sqrt(dx * dx + dy * dy);
				if (!waterEnd) {
					const size_t base = pscale.size() >= order.size() ? pscale.size() - order.size() : 0;
					if (order.size() >= 1) pscale[base + order.size() - 1] = kUpstreamLeafScale;
					if (order.size() >= 2) pscale[base + order.size() - 2] = kUpstreamPrevScale;
				}
				if (!waterEnd && l > kUpstreamTaperStop + 4.0f) {
					const P2 mid{leaf.x + dx / l * kUpstreamTaperStop, leaf.y + dy / l * kUpstreamTaperStop};
					pts.push_back(mid);
					pscale.push_back(kUpstreamTipScale);
					pts.push_back(e);
					pscale.push_back(kUpstreamTipScale);
				} else {
					pts.push_back(e);
					pscale.push_back(waterEnd ? kMouthFlareScale : kUpstreamTipScale);
				}
			}
		}
		if (pts.size() >= 2) {
			std::vector<P2> smoothPts;
			std::vector<float> smoothScales;
			Chaikin(pts, pscale, 2, smoothPts, smoothScales);
			RiverPath mainPath = SampleSmooth(smoothPts, smoothScales, 3);
			addTributaryConnectors(mainPath, paths);
			paths.push_back(std::move(mainPath));
		}
	}
}

inline void BuildMesh(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                      const c5r::heightfield::HeightGrid& g, c5r::water::Mesh& out)
{
	out = c5r::water::Mesh();
	std::vector<RiverPath> paths;
	BuildPaths(recs, n, w, h, g, paths);
	bool any = false;
	for (const RiverPath& rp : paths) {
		if (rp.pts.size() < 2) continue;
		std::vector<float> zs;
		zs.reserve(rp.pts.size());
		for (const P2& p : rp.pts) zs.push_back(RiverSurfaceZ(g, p));
		AppendRibbon(out, rp, kRibbonHalfWidth, zs);
		any = true;
	}
	if (any) {
		out.stride = 32;
		out.indexFormat = DXGI_FORMAT_R32_UINT;
		c5r::water::Mesh::Draw d;
		d.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
		d.indexCount = static_cast<uint32_t>(out.ib.size() / 4);
		d.pass = 4;
		out.draws.push_back(d);
	}
}

// Carves the same centre paths into the height field: the water surface follows the
// original terrain along the centreline; the bed is kCarveDepth below it, the
// underwater slope reaches the surface at kRibbonHalfWidth and the visible bank rises
// to the original terrain at kCarveOuterRadius.
inline bool CarveChannel(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                         c5r::heightfield::HeightGrid& g)
{
	if (!recs || w == 0 || h == 0 || n != static_cast<size_t>(w) * h || g.h.empty() ||
	    g.samplesX == 0 || g.samplesY == 0 || g.sx <= 0.0f || g.sy <= 0.0f || g.sz <= 0.0f)
		return false;
	std::vector<RiverPath> paths;
	BuildPaths(recs, n, w, h, g, paths);
	if (paths.empty()) return false;

	struct Seg { P2 a, b; float za, zb; float sa, sb; };
	std::vector<Seg> segs;
	float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
	for (const RiverPath& rp : paths) {
		const std::vector<P2>& path = rp.pts;
		for (size_t i = 0; i + 1 < path.size(); ++i) {
			const P2& a = path[i];
			const P2& b = path[i + 1];
			const float sa = i < rp.scale.size() ? rp.scale[i] : 1.0f;
			const float sb = i + 1 < rp.scale.size() ? rp.scale[i + 1] : 1.0f;
			segs.push_back({a, b, RiverSurfaceZ(g, a), RiverSurfaceZ(g, b), sa, sb});
			minx = (std::min)(minx, (std::min)(a.x, b.x));
			maxx = (std::max)(maxx, (std::max)(a.x, b.x));
			miny = (std::min)(miny, (std::min)(a.y, b.y));
			maxy = (std::max)(maxy, (std::max)(a.y, b.y));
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
	const int sp = static_cast<int>(c5r::heightfield::kSamplesPerPlot);
	const int marginLeft = static_cast<int>(c5r::heightfield::marginLeft(g.wrapX));
	for (int r = r0; r <= r1; ++r) {
		const int plotY = r / sp - 2;
		if (plotY < 0 || plotY >= static_cast<int>(h)) continue;
		const float py = r * g.sy - g.oy;
		for (int c = c0; c <= c1; ++c) {
			int plotX = c / sp - marginLeft;
			if (g.wrapX) plotX = ((plotX % static_cast<int>(w)) + static_cast<int>(w)) % static_cast<int>(w);
			else if (plotX < 0 || plotX >= static_cast<int>(w)) continue;
			// Never carve water plots (sea/lake): lowering the sea bed near the
			// mouth showed as a dark triangular fan through the transparent water.
			if (recs[static_cast<size_t>(plotY) * w + static_cast<size_t>(plotX)].plotType == 3)
				continue;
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
			const float ts = bestT * bestT * (3.0f - 2.0f * bestT);
			const float sc = std::max(0.05f, bs.sa + (bs.sb - bs.sa) * ts);
			const float bedHalf = kCarveBedHalfWidth * sc;
			const float ribbonHalf = kRibbonHalfWidth * sc;
			const float outer = kCarveOuterRadius * sc;
			const float depth = kCarveDepth * (0.4f + 0.6f * sc);
			const float bedZ = waterZ - depth;
			if (origZ <= bedZ + 0.05f) continue;
			float z;
			if (d <= bedHalf) {
				z = bedZ;
			} else if (d <= ribbonHalf) {
				float t = (d - bedHalf) / (ribbonHalf - bedHalf);
				t = std::min(1.0f, std::max(0.0f, t));
				const float sm = t * t * (3.0f - 2.0f * t);
				z = bedZ + (waterZ - bedZ) * sm;
			} else {
				float t = (d - ribbonHalf) / (outer - ribbonHalf);
				t = std::min(1.0f, std::max(0.0f, t));
				z = waterZ + (origZ - waterZ) * (t * t * (3.0f - 2.0f * t));
			}
			const long nh = static_cast<long>(z * 255.0f / g.sz + 0.5f);
			const uint16_t nv = static_cast<uint16_t>(nh < 0 ? 0 : (nh > 65535 ? 65535 : nh));
			if (nv < hv) { hv = nv; changed = true; }
		}
	}
	return changed;
}

}} // namespace srvrender::greatriver
