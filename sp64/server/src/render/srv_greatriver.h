// srv_greatriver.h - procedural Great River geometry from the renderer's plot table.
//
// A Great River plot is land carrying the feature whose art tag is
// ART_DEF_FEATURE_SP_GREAT_RIVER. Each component supplies a smoothed stem and
// optional branches. The same paths drive the water ribbons and terrain channel.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <set>
#include <utility>
#include <vector>
#include "c5r/arc/arc.h"
#include "c5r/heightfield/heightfield.h"
#include "c5r/water/water.h"
#include "srv_liveterrain_features.h"
#include "srv_greatriver_clip.h"
#include "srv_render_common.h"
#include "../feed/srv_feed.h"

namespace srvrender { namespace greatriver {

struct P2 { float x = 0, y = 0; };
struct RiverPath {
	std::vector<P2> pts;
	std::vector<float> scale;   // per-point width factor (1 = full Great River width)
	bool bankDecal = true;      // false for narrow tributary connectors
	bool frontWater = false, backWater = false;
	size_t frontReceiver = size_t(-1), backReceiver = size_t(-1);
	// uv1.x per point: the stock water diffuse/alpha textures are sampled with a
	// CLAMP sampler and their alpha fades at both ends of U, so uv1.x must stay
	// inside 0..1 over the whole ribbon (0 = source fade, 1 = mouth fade).
	std::vector<float> uvAlong;
	int waterPriority = 0;     // stem, wide branch, then short thin/water connections
	// Optional surface height per point (empty = terrain - drop). Stock joins use
	// it: the tapped terrain under a thin river is its carved trough, so the
	// terrain-derived height there would sink the Great River surface.
	std::vector<float> zOverride;
};

static const char* const kFeatureType = "FEATURE_SP_GREAT_RIVER";
// Restored to the look preferred in game: 16-unit water ribbon, no terrain carve.
// (A2's 22-unit ribbon + carved banks made the river bed and banks too wide and
// dark; the local weld and mouth work continues offline before touching this.)
static const float kRibbonWidth = 16.0f;
static const float kRibbonHalfWidth = 8.0f;
static const float kCarveBedHalfWidth = 5.5f;
static const float kCarveOuterRadius = 14.0f;
static const float kCarveDepth = 1.00f;         // visible channel depth under the water surface
static const float kRiverSurfaceDrop = 0.90f;
static const float kCoastCarveFade = 0.65f;     // height above the receiving water plane
// The global sea/lake water plane is drawn after the terrain at g.waterZ. Any
// carved terrain below it shows the sea plane ("thick channel") instead of the
// river water, so the river surface and the carved bed must stay above it.
// The sea plane is drawn at g.waterZ and the terrain's drawn height is quantised
// to g.sz (0.2). A bed only 0.08 above the water plane sat inside the sea
// surface (the teal patches over the Great River channel): the floor and the
// river surface must clear the water plane by more than a wave. At the mouth
// the lift tapers back to a small value so the river still meets the sea.
static const float kWaterLift = 0.82f;          // river surface minimum above the water plane (inland)
static const float kCarveFloorLift = 0.66f;     // carved terrain minimum above the water plane (high-byte safe)
static const float kMouthEndLift = 0.16f;       // the lift at the sea end of a mouth
static const float kMouthLiftTaper = 56.0f;     // world units over which the lift falls to kMouthEndLift
static const float kCarveUnderSurface = 0.02f;  // bed at least this far below the water surface
static const float kRiverSurfaceBias = 0.02f;   // our ribbon sits just above the stock river mesh at the join
static const float kMainBankDrop = 1.35f;
// Stock thin-river uv0 calibration from the tapped mesh vertices: uv0 is an
// along/across parameterisation, about 0.0111 per world unit along the river
// and 0.0473 per world unit across.  The LEAN ripple textures use uv0.
static const float kUv0AlongPerWorld = 0.0111f;
static const float kUv0AcrossPerWorld = 0.0473f;
// At an upstream connector to the original thin river the channel narrows
// from the full Great River width to this fraction of it.
static const float kUpstreamTipScale = 0.55f;
// Keep the mouth at river width for now: flaring at the coast made a
// trapezoidal water plate where the river met the sea/lake.
static const float kMouthFlareScale = 1.75f;   // estuary flare at the sea/lake end
static const float kMouthFlareLen = 34.0f;     // world length over which the flare grows
static const float kUpstreamPrevScale = 0.88f;
static const float kUpstreamLeafScale = 0.72f;
static const float kUpstreamTaperStop = 64.0f;   // taper over a full tile before the join
static const float kStockJoinInset = 3.0f;
static const float kWaterEndFade = 5.0f;
static const float kStockJoinU = 0.55f;
// The stock thin-river mesh is NOT a 27.6-unit-wide strip. The EXE's river mesh
// builder (0x738D10 / 0x631990) gives the strip a narrow bank width along its
// body and a quadratic FLARE over the last points when the river has no
// continuation: 27.6 units is that flare's end width, the "impact triangle" the
// stock mesh draws at a dead end, not the strip. The body is about 8-9 units
// wide (the picture's narrow river), so the Great River's join is authored at
// this fraction of its own 16-unit width. The stock flare itself is clipped
// from the stock mesh near the dock by the water scene.
static const float kStockJoinScale = 0.55f;
static const float kStockJoinOverlap = 18.0f;  // how far a join reaches into the thin river (covers its fade)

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

// Uniform arc-length resampling of a polyline at 'spacing' world units.
inline std::vector<P2> ResampleUniform(const std::vector<P2>& pts, float spacing)
{
	std::vector<P2> out;
	if (pts.size() < 2) return pts;
	std::vector<float> cum(pts.size(), 0.0f);
	for (size_t i = 1; i < pts.size(); ++i)
		cum[i] = cum[i - 1] + std::hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
	const float total = cum.back();
	if (total <= spacing * 1.5f) { out.push_back(pts.front()); out.push_back(pts.back()); return out; }
	out.push_back(pts.front());
	size_t seg = 1;
	for (float d = spacing; d < total - 0.2f; d += spacing) {
		while (seg < pts.size() && cum[seg] < d) ++seg;
		if (seg >= pts.size()) break;
		const float segLen = cum[seg] - cum[seg - 1];
		const float t = segLen > 1e-6f ? (d - cum[seg - 1]) / segLen : 0.0f;
		out.push_back({pts[seg - 1].x + (pts[seg].x - pts[seg - 1].x) * t,
		               pts[seg - 1].y + (pts[seg].y - pts[seg - 1].y) * t});
	}
	if (std::hypot(out.back().x - pts.back().x, out.back().y - pts.back().y) > spacing * 0.25f)
		out.push_back(pts.back());
	else
		out.back() = pts.back();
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

// Fallback surface for paths without a running-minimum profile: local ground
// minus the drop, never below the water plane (plus the lift). The main stem
// uses the stock river's running-minimum level instead (see makeChainPath).
inline float RiverSurfaceZ(const c5r::heightfield::HeightGrid& g, const P2& p)
{
	const float z = RiverTerrainZ(g, p);
	return (std::max)(z - kRiverSurfaceDrop, g.waterZ + kWaterLift) + kRiverSurfaceBias;
}

struct BankSection {
	P2 centre, normal;
	float along, scale, surfaceZ;
	// Per-side width multipliers (left = +normal, right = -normal). The two
	// banks move independently so the channel is not a constant-width ribbon.
	float leftFactor = 1.0f, rightFactor = 1.0f;
	float bend = 0.0f; // positive when the left bank is inside the bend
	float ribbonHalf() const { return kRibbonHalfWidth * scale; }
	float leftHalf() const { return kRibbonHalfWidth * scale * leftFactor; }
	float rightHalf() const { return kRibbonHalfWidth * scale * rightFactor; }
};

inline float BankSmooth(float t)
{
	t = (std::max)(0.0f, (std::min)(1.0f, t));
	return t * t * (3.0f - 2.0f * t);
}

// Sample both sides from the same cross sections for water and terrain. The
// two wavelengths push the banks sideways around the original stem with no
// change to the authored width/taper. Leave the last few units untouched so
// neither the position nor the tangent of a dock/mouth changes. Branches keep
// their existing shape and UVs.
inline std::vector<BankSection> BuildBankSections(const RiverPath& rp, const c5r::heightfield::HeightGrid& g)
{
	std::vector<BankSection> sections;
	const auto& path = rp.pts;
	const size_t n = path.size();
	if (n < 2) return sections;
	std::vector<float> cum(n, 0.0f);
	for (size_t i = 1; i < n; ++i) {
		const float dx = path[i].x - path[i - 1].x, dy = path[i].y - path[i - 1].y;
		cum[i] = cum[i - 1] + std::sqrt(dx * dx + dy * dy);
	}
	sections.reserve(n);
	for (size_t i = 0; i < n; ++i) {
		const P2& a = path[i == 0 ? i : i - 1];
		const P2& b = path[i + 1 == n ? i : i + 1];
		const float dx = b.x - a.x, dy = b.y - a.y;
		const float length = std::sqrt(dx * dx + dy * dy);
		const P2 normal = length > 1e-6f ? P2{-dy / length, dx / length} : P2{0.0f, 1.0f};
		const float scale = i < rp.scale.size() ? rp.scale[i] : 1.0f;
		const float endDist = (std::min)(cum[i], cum.back() - cum[i]);
		const float s = cum[i];
		const float shift = rp.waterPriority == 0 ?
		    scale * BankSmooth((endDist - 5.0f) / 23.0f) *
		    (1.05f * std::sin(s / 6.3f) + 0.55f * std::sin(s / 13.7f + 0.8f)) : 0.0f;
		// Coastline-like irregularity: two independent low-frequency waves per
		// side give a naturally varying width and asymmetric banks. Fade to 0
		// near both ends so docks and mouths keep their authored width.
		const float endFade = rp.waterPriority == 0 ? BankSmooth((endDist - 6.0f) / 22.0f) : 0.0f;
		const float aL = 0.15f * std::sin(s / 18.5f + 0.7f) + 0.08f * std::sin(s / 7.9f + 2.1f);
		const float aR = 0.15f * std::sin(s / 21.3f + 3.4f) + 0.08f * std::sin(s / 8.7f + 0.3f);
		const float fL = 1.0f + endFade * (std::max)(-0.22f, (std::min)(0.22f, aL));
		const float fR = 1.0f + endFade * (std::max)(-0.22f, (std::min)(0.22f, aR));
		const P2& p = path[i];
		const float surfaceZ = i < rp.zOverride.size() ? rp.zOverride[i] : RiverSurfaceZ(g, p);
		// Measure the turn over a fixed world distance, independent of station density.
		float bend = 0.0f;
		if (endFade > 0.0f) {
			size_t lo = i, hi = i;
			while (lo && s - cum[lo] < 12.0f) --lo;
			while (hi + 1 < n && cum[hi] - s < 12.0f) ++hi;
			const float ux = p.x - path[lo].x, uy = p.y - path[lo].y;
			const float vx = path[hi].x - p.x, vy = path[hi].y - p.y;
			const float len = std::hypot(ux, uy) * std::hypot(vx, vy);
			if (len > 0.001f)
				bend = endFade * (std::max)(-1.0f, (std::min)(1.0f, 2.5f * (ux*vy - uy*vx) / len));
		}
		sections.push_back({{p.x + normal.x * shift, p.y + normal.y * shift}, normal,
		                    s, scale, surfaceZ, fL, fR, bend});
	}
	return sections;
}

inline float BankCarveZ(float distance, float scale, float surfaceZ, float origZ, float floorZ, float inside = 0.0f)
{
	const float bedHalf = kCarveBedHalfWidth * scale;
	const float ribbonHalf = kRibbonHalfWidth * scale;
	const float outer = kCarveOuterRadius * scale;
	float bedZ = surfaceZ - kCarveDepth * (0.4f + 0.6f * scale);
	// The stock carve has a hard floor just under the water height; without it
	// the sea plane floods the channel (the teal patches in game).
	if (bedZ < floorZ) bedZ = floorZ;
	const float maxBed = surfaceZ - kCarveUnderSurface;
	if (bedZ > maxBed) bedZ = maxBed;
	if (distance <= bedHalf) return bedZ;
	if (distance <= ribbonHalf)
		return bedZ + (surfaceZ - bedZ) * BankSmooth((distance - bedHalf) / (ribbonHalf - bedHalf));
	// Low shelf on the inside, steep rise on the outside. Both endpoints stay fixed.
	const float u = (std::min)(1.0f, (distance - ribbonHalf) / (outer - ribbonHalf));
	return surfaceZ + (origZ - surfaceZ) * BankSmooth(u - 0.85f * inside * u * (1.0f - u));
}

inline float CoastCarveWeight(uint16_t height, const c5r::heightfield::HeightGrid& g)
{
	// TerrainShader draws the high byte at g.sz per step. The original visible
	// shoreline is a better protection boundary than the rectangular storage
	// block a sample happens to fall in, or even the hex edge. Leave its wet
	// side untouched, and taper lowering on the dry side into that boundary.
	const float drawnZ = static_cast<float>(height >> 8) * g.sz;
	return BankSmooth((drawnZ - g.waterZ) / kCoastCarveFade);
}

// A thin-river confluence must not keep the main river's old bank fade on the
// interior side of the junction. Return a per-section, per-side weight that
// moves uv1.y towards the opaque centre of the stock river atlas. The other
// bank and all sections beyond the short junction zone are untouched.
inline std::vector<std::array<float, 2>> JunctionBankWeights(
    const RiverPath& main, const std::vector<BankSection>& sections, const std::vector<RiverPath>& paths)
{
	std::vector<std::array<float, 2>> weights(sections.size(), {0.0f, 0.0f});
	if (sections.empty()) return weights;
	for (const RiverPath& branch : paths) {
		// only the short thin-river connectors (priority 2) blend the main bank;
		// the unified thin-river chains (priority 3) are separate ribbons
		if (&branch == &main || branch.waterPriority != 2 || branch.pts.size() < 2) continue;
		// The branch runs from the thin river vertex to its attach point on the
		// main bank; the attach point is the last point.
		const P2& root = branch.pts.back();
		size_t nearest = 0;
		float best = 1e30f;
		for (size_t i = 0; i < sections.size(); ++i) {
			const float dx = root.x - sections[i].centre.x, dy = root.y - sections[i].centre.y;
			const float d2 = dx * dx + dy * dy;
			if (d2 < best) { best = d2; nearest = i; }
		}
		const size_t prev = branch.pts.size() - 2;
		const float dx = branch.pts[prev].x - root.x, dy = branch.pts[prev].y - root.y;
		const int side = dx * sections[nearest].normal.x + dy * sections[nearest].normal.y >= 0.0f ? 0 : 1;
		for (size_t i = 0; i < sections.size(); ++i) {
			const float distance = std::fabs(sections[i].along - sections[nearest].along);
			const float weight = 1.0f - BankSmooth(distance / 8.0f);
			weights[i][side] = (std::max)(weights[i][side], weight);
		}
	}
	return weights;
}

// A Great River plot's hexagon (its six corners, ordered counter-clockwise
// for the "inside" test below). The terrain carve, the water ribbon and the
// bank decals are clipped to the union of these cells: the Great River belongs
// to its feature plots only and must not paint soil, water or a channel on a
// neighbouring tile the chain passes by (a forest or hill tile the bank of a
// bend used to sweep over).
struct GreatHex { P2 c[6]; float minx, maxx, miny, maxy; };

inline std::vector<GreatHex> BuildGreatHexes(const SrvFeed::PlotRecord* recs, uint32_t w, uint32_t h,
                                             const c5r::heightfield::HeightGrid& g, bool sampleSpace,
                                             const std::set<size_t>* receivers = nullptr)
{
	std::vector<GreatHex> out;
	if (!recs || w == 0 || h == 0) return out;
	bool any = false;
	for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n && !any; ++i)
		if (IsGreatRiver(recs[i])) any = true;
	if (!any) return out;
	const float wrapW = c5r::arc::worldWidth(g);
	auto wrapDelta = [&](float dx) {
		if (g.wrapX && wrapW > 0.0f) {
			if (dx > wrapW * 0.5f) dx -= wrapW;
			else if (dx < -wrapW * 0.5f) dx += wrapW;
		}
		return dx;
	};
	float p00[2], p10[2], p01[2];
	c5r::arc::plotToWorldXY(g, 0, 0, p00);
	c5r::arc::plotToWorldXY(g, w > 1 ? static_cast<int32_t>(1) : 0, 0, p10);
	c5r::arc::plotToWorldXY(g, 0, h > 1 ? static_cast<int32_t>(1) : 0, p01);
	// World offsets of one axial step (q = x - (y >> 1), r = y).
	const P2 A{wrapDelta(p10[0] - p00[0]), p10[1] - p00[1]};
	const P2 B{wrapDelta(p01[0] - p00[0]), p01[1] - p00[1]};
	static const int dq[6] = {1, 1, 0, -1, -1, 0};
	static const int dr[6] = {0, -1, -1, 0, 1, 1};
	out.reserve(16);
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t tile = static_cast<size_t>(y) * w + x;
			if (receivers ? !receivers->count(tile) : !IsGreatRiver(recs[tile])) continue;
			float cw[2];
			c5r::arc::plotToWorldXY(g, static_cast<int32_t>(x), static_cast<int32_t>(y), cw);
			GreatHex hx;
			for (int v = 0; v < 6; ++v) {
				// The corner between directions v and v+1 is the centroid of the
				// tile and its two neighbours in those directions.
				const float ex = (dq[v] + dq[(v + 1) % 6]) / 3.0f;
				const float ey = (dr[v] + dr[(v + 1) % 6]) / 3.0f;
				P2 q{cw[0] + A.x * ex + B.x * ey, cw[1] + A.y * ex + B.y * ey};
				if (sampleSpace) q = {(q.x + g.ox) / g.sx, (q.y + g.oy) / g.sy};
				hx.c[v] = q;
			}
			double area = 0.0;
			for (int v = 0; v < 6; ++v) {
				const P2& a = hx.c[v];
				const P2& b = hx.c[(v + 1) % 6];
				area += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
			}
			if (area < 0.0)
				for (int v = 0; v < 3; ++v) std::swap(hx.c[v], hx.c[5 - v]);
			hx.minx = hx.maxx = hx.c[0].x;
			hx.miny = hx.maxy = hx.c[0].y;
			for (int v = 1; v < 6; ++v) {
				hx.minx = (std::min)(hx.minx, hx.c[v].x);
				hx.maxx = (std::max)(hx.maxx, hx.c[v].x);
				hx.miny = (std::min)(hx.miny, hx.c[v].y);
				hx.maxy = (std::max)(hx.maxy, hx.c[v].y);
			}
			out.push_back(hx);
		}
	}
	return out;
}

// Clips one triangle (M floats per vertex: x, y, then attributes interpolated
// linearly) to the union of the Great River hexagons and passes every resulting
// triangle to emit. The cells have disjoint interiors, so clipping against each
// overlapping cell and summing gives the clipped region of the triangle.
template <int M, class Emit>
inline void EmitClippedTriangle(const float tri[3][M], const std::vector<GreatHex>& cells, Emit&& emit)
{
	if (cells.empty()) return;
	float tminx = tri[0][0], tmaxx = tri[0][0], tminy = tri[0][1], tmaxy = tri[0][1];
	for (int i = 1; i < 3; ++i) {
		tminx = (std::min)(tminx, tri[i][0]);
		tmaxx = (std::max)(tmaxx, tri[i][0]);
		tminy = (std::min)(tminy, tri[i][1]);
		tmaxy = (std::max)(tmaxy, tri[i][1]);
	}
	for (const GreatHex& cell : cells) {
		if (cell.maxx < tminx || cell.minx > tmaxx || cell.maxy < tminy || cell.miny > tmaxy) continue;
		float poly[16][M];
		float next[16][M];
		int np = 3;
		for (int i = 0; i < 3; ++i)
			for (int k = 0; k < M; ++k) poly[i][k] = tri[i][k];
		for (int e = 0; e < 6 && np > 0; ++e) {
			const P2& a = cell.c[e];
			const P2& b = cell.c[(e + 1) % 6];
			auto sideOf = [&](const float* p) {
				return (b.x - a.x) * (p[1] - a.y) - (b.y - a.y) * (p[0] - a.x);
			};
			int nn = 0;
			for (int i = 0; i < np && nn < 15; ++i) {
				const float* cur = poly[i];
				const float* prv = poly[(i + np - 1) % np];
				const float sc = sideOf(cur), sp = sideOf(prv);
				const bool inCur = sc >= 0.0f, inPrv = sp >= 0.0f;
				auto crossing = [&]() {
					const float den = sp - sc;
					const float t = std::fabs(den) > 1e-12f ? sp / den : 0.0f;
					for (int k = 0; k < M; ++k) next[nn][k] = prv[k] + (cur[k] - prv[k]) * t;
					++nn;
				};
				if (inCur) {
					if (!inPrv) crossing();
					if (nn < 16) { for (int k = 0; k < M; ++k) next[nn][k] = cur[k]; ++nn; }
				} else if (inPrv) {
					crossing();
				}
			}
			np = nn;
			for (int i = 0; i < np; ++i)
				for (int k = 0; k < M; ++k) poly[i][k] = next[i][k];
		}
		for (int i = 1; i + 1 < np; ++i) {
			const float ax = poly[i][0] - poly[0][0], ay = poly[i][1] - poly[0][1];
			const float bx = poly[i + 1][0] - poly[0][0], by = poly[i + 1][1] - poly[0][1];
			if (std::fabs(ax * by - ay * bx) <= 1e-4f) continue;
			emit(poly[0], poly[i], poly[i + 1]);
		}
	}
}

inline void AppendRibbon(c5r::water::Mesh& m, junction::Coverage& coverage,
                         const RiverPath& rp, const std::vector<BankSection>& sections,
                         const std::vector<std::array<float, 2>>* junctionBanks = nullptr,
                         const std::vector<GreatHex>* clipCells = nullptr,
                         bool useCoverage = true)
{
	const size_t n = sections.size();
	if (n < 2) return;
	std::vector<junction::Vertex> vertices;
	vertices.reserve(n * 2);
	for (size_t i = 0; i < n; ++i) {
		const BankSection& bank = sections[i];
		const P2& p = bank.centre;
		const float leftHalf = bank.leftHalf(), rightHalf = bank.rightHalf();
		const P2 left{p.x + bank.normal.x * leftHalf, p.y + bank.normal.y * leftHalf};
		const P2 right{p.x - bank.normal.x * rightHalf, p.y - bank.normal.y * rightHalf};
		const float uvAlongX = i < rp.uvAlong.size()
		                           ? rp.uvAlong[i]
		                           : (bank.along / (sections.back().along > 1e-6f ? sections.back().along : 1.0f));
		for (int side = 0; side < 2; ++side) {
			const P2& q = side == 0 ? left : right;
			// uv0 (LEAN ripple, wrap): along/across in world units, scaled like
			// the stock thin-river mesh.
			// uv1 (diffuse + alpha, clamp): along normalised 0..1 (fades at both
			// ends), across 0/1.
			float across = side == 0 ? 1.0f : 0.0f;
			if (junctionBanks && i < junctionBanks->size()) {
				const float weight = (*junctionBanks)[i][side];
				across += (0.5f - across) * weight;
			}
			// Stock thin-river uv0 across: 0.5 +- (0.102 + 0.0395 * half width).
			// Use that for the calibrated thin-river chains.
			const float uv0Across = (rp.waterPriority == 3)
			    ? 0.5f + (side == 0 ? 1.0f : -1.0f) * (0.102f + 0.0395f * (side == 0 ? leftHalf : rightHalf))
			    : 0.5f + (side == 0 ? leftHalf : -rightHalf) * kUv0AcrossPerWorld;
			// Thin-river chains are stored mouth -> source (along grows upstream),
			// matching the stock mesh where u0 is 0 at the mouth and grows upstream;
			// the Great River main stem runs source -> mouth and uses total - along.
			const float uv0Along = (rp.waterPriority == 3)
			    ? bank.along * kUv0AlongPerWorld
			    : (sections.back().along - bank.along) * kUv0AlongPerWorld;
			vertices.push_back({q.x, q.y, bank.surfaceZ,
			                     uv0Along,
			                     uv0Across,
			                     1.0f - uvAlongX, across, 0.0f});
		}
	}
	std::vector<junction::Triangle> triangles;
	triangles.reserve((n - 1) * 2);
	for (size_t i = 0; i + 1 < n; ++i) {
		const size_t l = i * 2;
		triangles.push_back({vertices[l], vertices[l + 1], vertices[l + 3]});
		triangles.push_back({vertices[l], vertices[l + 3], vertices[l + 2]});
	}
	if (clipCells && !clipCells->empty()) {
		std::vector<junction::Triangle> clipped;
		clipped.reserve(triangles.size());
		for (const junction::Triangle& t : triangles) {
			float tri[3][8];
			for (int i = 0; i < 3; ++i)
				for (int k = 0; k < 8; ++k) tri[i][k] = t[i][k];
			EmitClippedTriangle<8>(tri, *clipCells,
			    [&](const float* a, const float* b, const float* c) {
				    junction::Triangle nt;
				    for (int k = 0; k < 8; ++k) {
					    nt[0][k] = a[k];
					    nt[1][k] = b[k];
					    nt[2][k] = c[k];
				    }
				    clipped.push_back(nt);
			    });
		}
		triangles.swap(clipped);
	}
	auto emit = [&](const junction::Triangle& tri) {
		for (const auto& v : tri) {
			const uint32_t index = static_cast<uint32_t>(m.vb.size() / 32);
			const auto* ib = reinterpret_cast<const uint8_t*>(&index);
			m.ib.insert(m.ib.end(), ib, ib + sizeof(index));
			const auto* vb = reinterpret_cast<const uint8_t*>(v.data());
			m.vb.insert(m.vb.end(), vb, vb + v.size() * sizeof(float));
		}
	};
	if (useCoverage) {
		coverage.append(triangles, emit);
	} else {
		// No coverage clipping: every ribbon keeps its own triangles and its
		// alpha-faded edges overlap smoothly at junctions (no straight cuts).
		for (const junction::Triangle& t : triangles) emit(t);
	}
}

// Unified river network switch (default on; SP_UNIFIED_RIVERS=0 disables).
inline bool UnifiedRiversEnabled()
{
	if (const char* e = std::getenv("SP_UNIFIED_RIVERS")) return e[0] == '1' && e[1] == 0;
	return true;
}

inline bool InGreatTile(const std::vector<GreatHex>& cells, float px, float py) {
	for (const GreatHex& cell : cells) {
		if (px < cell.minx || px > cell.maxx || py < cell.miny || py > cell.maxy) continue;
		bool inside = true;
		for (int e = 0; e < 6; ++e) {
			const P2& a = cell.c[e];
			const P2& b = cell.c[(e + 1) % 6];
			if ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x) < -0.01f) { inside = false; break; }
		}
		if (inside) return true;
	}
	return false;
}

// One or more smoothed centre paths in world sample coordinates.
inline void BuildPaths(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                       const c5r::heightfield::HeightGrid& g, std::vector<RiverPath>& paths,
                       std::vector<P2>* stockDocks = nullptr, bool includeThinRivers = false)
{
	paths.clear();
	if (stockDocks) stockDocks->clear();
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
	const auto cells = BuildGreatHexes(recs, w, h, g, false);


	std::vector<int32_t> adj(n * 6, -1);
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
	// Does the edge from plot idx in our axial direction d (0 E, 1 SE, 2 SW,
	// 3 W, 4 NW, 5 NE) carry a surviving thin river?  An edge's bit is owned by
	// the plot on its western/north-western side: E/SE/SW by idx, W/NW/NE by
	// the neighbour on the opposite side.
	auto edgeRiver = [&](size_t idx, int d) -> bool {
		size_t j;
		if (!plotNeighbour(idx, d, j)) return false;
		const SrvFeed::PlotRecord& r = recs[idx];
		const SrvFeed::PlotRecord& rj = recs[j];
		const uint8_t k = SrvFeed::kPlotKnownRiverEdges;
		switch (d) {
		case 0: return (r.known & k) && (r.riverEdges & 1) != 0;
		case 1: return (r.known & k) && (r.riverEdges & 2) != 0;
		case 2: return (r.known & k) && (r.riverEdges & 4) != 0;
		case 3: return (rj.known & k) && (rj.riverEdges & 1) != 0;
		case 4: return (rj.known & k) && (rj.riverEdges & 2) != 0;
		case 5: return (rj.known & k) && (rj.riverEdges & 4) != 0;
		default: return false;
		}
	};
	auto directionBetween = [&](size_t a, size_t b) -> int {
		for (int d = 0; d < 6; ++d) {
			size_t j;
			if (plotNeighbour(a, d, j) && j == b) return d;
		}
		return -1;
	};
	auto waterAtLeast = [&](size_t source, int wanted) {
		std::vector<uint8_t> wet(n, 0);
		std::vector<size_t> queue(1, source);
		wet[source] = 1;
		for (size_t qi = 0; qi < queue.size() && static_cast<int>(queue.size()) < wanted; ++qi) {
			for (int d = 0; d < 6; ++d) {
				size_t j;
				if (!plotNeighbour(queue[qi], d, j) || wet[j] || recs[j].plotType != 3) continue;
				wet[j] = 1;
				queue.push_back(j);
				if (static_cast<int>(queue.size()) >= wanted) break;
			}
		}
		return static_cast<int>(queue.size()) >= wanted;
	};
	auto hasBigWater = [&](size_t tile) {
		for (int d = 0; d < 6; ++d) {
			size_t j;
			if (plotNeighbour(tile, d, j) && recs[j].plotType == 3 && waterAtLeast(j, 8)) return true;
		}
		return false;
	};
	auto hasStockDock = [&](size_t tile) {
		for (int d = 0; d < 6; ++d) {
			size_t j;
			if (plotNeighbour(tile, d, j) && !great[j] && recs[j].plotType != 3 && edgeRiver(tile, d)) return true;
		}
		for (int v = 0; v < 6; ++v) {
			size_t A, B;
			if (!plotNeighbour(tile, v, A) || !plotNeighbour(tile, (v + 1) % 6, B)) continue;
			if (great[A] || great[B] || recs[A].plotType == 3 || recs[B].plotType == 3) continue;
			const int dAB = directionBetween(A, B);
			if (dAB >= 0 && edgeRiver(A, dAB)) return true;
		}
		return false;
	};
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			const size_t i = static_cast<size_t>(y) * w + x;
			if (!great[i]) continue;
			for (int d = 0; d < 6; ++d) {
				size_t j;
				if (!plotNeighbour(i, d, j) || !great[j]) continue;
				adj[i * 6 + d] = static_cast<int32_t>(j);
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
	// The coastline mesh is not necessarily on the hex bisector. Find the
	// ground/water crossing connected to the receiving water tile's centre.
	// Limit the inset so this does not recreate a long river plate over water.
	auto waterMouth = [&](size_t land, size_t water) -> P2 {
		const P2 a = centre[land];
		const float dx = wrapDelta(centre[water].x - a.x), dy = centre[water].y - a.y;
		auto at = [&](float t) { return P2{a.x + t * dx, a.y + t * dy}; };
		if (RiverTerrainZ(g, at(1.0f)) >= g.waterZ) return at(0.5f);
		const float length = std::sqrt(dx * dx + dy * dy);
		const int steps = (std::max)(2, static_cast<int>(std::ceil(length)));
		for (int i = steps - 1; i >= 0; --i) {
			const float t = static_cast<float>(i) / steps;
			if (RiverTerrainZ(g, at(t)) >= g.waterZ)
				return at((std::min)(1.0f, static_cast<float>(i) / steps + 0.25f));
		}
		return at(0.5f);
	};
	// The remaining stock edge extends from the hex corner towards the centre
	// of its edge. A short docking overlap avoids putting two fading caps
	// precisely end to end. Do not reach a different edge or water body.
	auto stockDock = [&](size_t A, size_t B, const P2& corner) -> P2 {
		const float dx = wrapDelta(centre[A].x - corner.x) * 0.5f + wrapDelta(centre[B].x - corner.x) * 0.5f;
		const float dy = (centre[A].y + centre[B].y) * 0.5f - corner.y;
		const float l = std::sqrt(dx * dx + dy * dy);
		if (l <= 1e-6f) return corner;
		const float t = (std::min)(0.5f, kStockJoinInset / l);
		return {corner.x + dx * t, corner.y + dy * t};
	};
	// The two vertices of the hex edge shared by adjacent plots A and B, each
	// the centroid of A, B and their common neighbour.
	auto sharedEdgeVertices = [&](size_t A, size_t B, P2 out[2]) -> int {
		int count = 0;
		const P2& base = centre[A];
		const float bx = wrapDelta(centre[B].x - base.x), by = centre[B].y - base.y;
		for (int d = 0; d < 6 && count < 2; ++d) {
			size_t C;
			if (!plotNeighbour(A, d, C) || C == B) continue;
			if (directionBetween(C, B) < 0) continue;
			const float cx = wrapDelta(centre[C].x - base.x), cy = centre[C].y - base.y;
			out[count++] = {base.x + (bx + cx) / 3.0f, base.y + (by + cy) / 3.0f};
		}
		return count;
	};
	auto vertexCorner = [&](size_t tile, int v, P2& out) -> bool {
		size_t A, B;
		if (!plotNeighbour(tile, v, A) || !plotNeighbour(tile, (v + 1) % 6, B)) return false;
		const P2& c = centre[tile];
		const float ax = wrapDelta(centre[A].x - c.x), ay = centre[A].y - c.y;
		const float bx = wrapDelta(centre[B].x - c.x), by = centre[B].y - c.y;
		out = {c.x + (ax + bx) / 3.0f, c.y + (ay + by) / 3.0f};
		return true;
	};
	// True when another surviving thin-river edge (other than the pair
	// (tile, skip)) meets vertex v of the tile (the vertex between neighbours v
	// and v+1). Tells the upstream end of a preserved edge from the end where
	// the river enters the Great River.
	auto otherRiverAtVertex = [&](size_t tile, int v, size_t skip) -> bool {
		size_t A, B;
		if (!plotNeighbour(tile, v, A) || !plotNeighbour(tile, (v + 1) % 6, B)) return false;
		if (A != skip && edgeRiver(tile, v)) return true;
		if (B != skip && edgeRiver(tile, (v + 1) % 6)) return true;
		const int dAB = directionBetween(A, B);
		if (A != skip && B != skip && dAB >= 0 && edgeRiver(A, dAB)) return true;
		return false;
	};
	// downDir: the downstream direction of the thin river at the dock (towards
	// the Great River), so the join's first cut can be perpendicular to the
	// same line as the stock strip's end cut.
	auto leafExtension = [&](size_t leaf, size_t prev, bool& waterEnd, size_t* waterTile, bool& stockEnd,
	                         P2* downDir) -> P2 {
		stockEnd = false;
		if (downDir) *downDir = {0.0f, 0.0f};
		const P2& a = centre[prev];
		const P2& b = centre[leaf];
		float ox = wrapDelta(b.x - a.x), oy = b.y - a.y;
		const float ol = std::sqrt(ox * ox + oy * oy);
		if (ol > 1e-6f) { ox /= ol; oy /= ol; } else { ox = 1.0f; oy = 0.0f; }
		bool haveWater = false;
		float bestWaterDot = -2.0f;
		size_t bestWater = static_cast<size_t>(-1);
		for (int d = 0; d < 6; ++d) {
			size_t j;
			if (!plotNeighbour(leaf, d, j) || great[j]) continue;
			const P2& c = centre[j];
			float dx = wrapDelta(c.x - b.x), dy = c.y - b.y;
			const float l = std::sqrt(dx * dx + dy * dy);
			if (l <= 1e-6f) continue;
			const float dot = (dx * ox + dy * oy) / l;
			const SrvFeed::PlotRecord& r = recs[j];
			if (r.plotType == 3 && waterAtLeast(j, 8)) {
				if (!haveWater || dot > bestWaterDot) {
					haveWater = true; bestWaterDot = dot;
					bestWater = j;
				}
			}
		}
		waterEnd = haveWater;
		if (waterTile) *waterTile = haveWater ? bestWater : static_cast<size_t>(-1);
		if (haveWater) return waterMouth(leaf, bestWater);
		// A preserved source edge may touch the Great River plot itself. Dock at
		// the vertex on the chain's upstream side (the vertex shared with the
		// previous chain tile), so the thin river continues into the wide river
		// instead of meeting it side-on at the edge midpoint.
		bool direct = false;
		float bestDirectDot = -2.0f;
		P2 directEnd = b;
		P2 directDown{0.0f, 0.0f};
		for (int d = 0; d < 6; ++d) {
			size_t j;
			if (!plotNeighbour(leaf, d, j) || great[j] || recs[j].plotType == 3 || !edgeRiver(leaf, d)) continue;
			const float dx = wrapDelta(centre[j].x - b.x), dy = centre[j].y - b.y;
			const float l = std::sqrt(dx * dx + dy * dy);
			if (l <= 1e-6f) continue;
			const float dot = (dx * ox + dy * oy) / l;
			if (!direct || dot > bestDirectDot) {
				direct = true;
				bestDirectDot = dot;
				P2 v[2];
				const int nv = sharedEdgeVertices(leaf, j, v);
				if (nv == 2) {
					// The preserved edge is on the chain tile itself. Its two
					// vertices are neighbours d and d-1 around the tile; the
					// downstream one (where the thin river enters the Great
					// River) is the one with no other thin river edge.
					const int va = d, vb = (d + 5) % 6;
					P2 ca, cb;
					const bool oa = otherRiverAtVertex(leaf, va, j);
					const bool ob = otherRiverAtVertex(leaf, vb, j);
					P2 vc, vf;
					if (oa != ob && vertexCorner(leaf, va, ca) && vertexCorner(leaf, vb, cb)) {
						vc = oa ? cb : ca;
						vf = oa ? ca : cb;
					} else {
						const float d0 = (v[0].x - a.x) * (v[0].x - a.x) + (v[0].y - a.y) * (v[0].y - a.y);
						const float d1 = (v[1].x - a.x) * (v[1].x - a.x) + (v[1].y - a.y) * (v[1].y - a.y);
						vc = d0 <= d1 ? v[0] : v[1];
						vf = d0 <= d1 ? v[1] : v[0];
					}
					directEnd = stockDock(leaf, j, vc);
					const float ux = vc.x - vf.x, uy = vc.y - vf.y;
					const float ul = std::sqrt(ux * ux + uy * uy);
					if (ul > 1e-6f) directDown = {ux / ul, uy / ul};
				} else {
					directEnd = {b.x + dx * 0.5f, b.y + dy * 0.5f};
				}
			}
		}
		if (direct) {
			stockEnd = true;
			if (downDir) *downDir = directDown;
			return directEnd;
		}
		// Upstream continuation: the surviving thin river ends at a vertex of
		// this hex (the edge between the two neighbours that meet there). Aim
		// at that vertex inside the hex; never shoot past it to a far edge.
		bool haveVertex = false;
		float bestVertexDot = -2.0f;
		P2 vertexEnd{b.x, b.y};
		P2 vertexDown{0.0f, 0.0f};
		for (int v = 0; v < 6; ++v) {
			size_t A, B;
			if (!plotNeighbour(leaf, v, A) || !plotNeighbour(leaf, (v + 1) % 6, B)) continue;
			if (great[A] || great[B]) continue;
			if (recs[A].plotType == 3 || recs[B].plotType == 3) continue;
			const int dAB = directionBetween(A, B);
			if (dAB < 0 || !edgeRiver(A, dAB)) continue;
			const float ax = wrapDelta(centre[A].x - b.x), ay = centre[A].y - b.y;
			const float bx = wrapDelta(centre[B].x - b.x), by = centre[B].y - b.y;
			const P2 V{b.x + (ax + bx) / 3.0f, b.y + (ay + by) / 3.0f};
			const float vx = V.x - b.x, vy = V.y - b.y;
			const float vl = std::sqrt(vx * vx + vy * vy);
			if (vl <= 1e-6f) continue;
			const float vdot = (vx * ox + vy * oy) / vl;
			if (!haveVertex || vdot > bestVertexDot) {
				haveVertex = true; bestVertexDot = vdot; vertexEnd = stockDock(A, B, V);
				// The other end of the edge (A, B) is upstream; the river
				// arrives from there into V.
				P2 e2[2];
				vertexDown = {0.0f, 0.0f};
				if (sharedEdgeVertices(A, B, e2) == 2) {
					const P2& other = (std::fabs(e2[0].x - V.x) < 0.01f && std::fabs(e2[0].y - V.y) < 0.01f)
					    ? e2[1] : e2[0];
					const float ux = V.x - other.x, uy = V.y - other.y;
					const float ul = std::sqrt(ux * ux + uy * uy);
					if (ul > 1e-6f) vertexDown = {ux / ul, uy / ul};
				}
			}
		}
		if (haveVertex) {
			stockEnd = true;
			if (downDir) *downDir = vertexDown;
			return vertexEnd;
		}
		return b;
	};

	// Along-coordinate (uv1.x, 0..1) at a point of a ribbon, for sharing the
	// water texture phase with branches that leave there.
	auto alongAt = [&](const RiverPath& rp, size_t idx) -> float {
		if (!rp.uvAlong.empty())
			return rp.uvAlong[(std::min)(idx, rp.uvAlong.size() - 1)];
		return 0.0f;
	};
	// Give sibling ribbons a common interior start; BuildMesh clips their
	// actual triangle footprints instead of estimating where the bank lies.
	// One branch per surviving thin-river edge: an edge can touch the chain at
	// both of its endpoints (a river running parallel to the chain), and two
	// chain tiles would otherwise each draw a connector to the same edge.
	std::set<std::pair<size_t, size_t>> usedThinEdges;

	// Reconnect surviving thin rivers around the converted chain. The generator
	// clears every edge of a Great River plot, so a thin river that reaches the
	// chain ends at a VERTEX of a chain hex. Every one of the six vertices is
	// checked, so a tributary arriving from any edge of the hex is handled. The
	// branch leaves the vertex along the thin river and merges into the main
	// heading DOWNSTREAM (the direction of increasing main index), never back
	// upstream: the attachment point is shifted downstream of the nearest point
	// and the end tangent is the main's downstream tangent.
	auto addThinRiverBranches = [&](const RiverPath& main, size_t tile, std::vector<RiverPath>& out) {
		if (main.pts.size() < 2 || !great[tile]) return;
		const auto mainSections = BuildBankSections(main, g);
		for (int v = 0; v < 6; ++v) {
			size_t A, B;
			if (!plotNeighbour(tile, v, A) || !plotNeighbour(tile, (v + 1) % 6, B)) continue;
			if (great[A] || great[B]) continue;
			if (recs[A].plotType == 3 || recs[B].plotType == 3) continue;
			const int dAB = directionBetween(A, B);
			if (dAB < 0 || !edgeRiver(A, dAB)) continue;
			// The chain tile's own river edge (the preserved source edge) is
			// already the direct continuation through leafExtension.
			if (edgeRiver(tile, v) || edgeRiver(tile, (v + 1) % 6)) continue;
			const std::pair<size_t, size_t> edgeKey = (std::min)(A, B) == A
			    ? std::make_pair(A, B) : std::make_pair(B, A);
			if (usedThinEdges.count(edgeKey)) continue;
			const P2& own = centre[tile];
			const float ax = wrapDelta(centre[A].x - own.x), ay = centre[A].y - own.y;
			const float bx = wrapDelta(centre[B].x - own.x), by = centre[B].y - own.y;
			const P2 corner{own.x + (ax + bx) / 3.0f, own.y + (ay + by) / 3.0f};
			P2 edgeV[2];
			if (sharedEdgeVertices(A, B, edgeV) != 2) continue;
			// Vc: the corner at the chain tile. Vfar: the other end of the thin
			// river edge (upstream). The river flows Vfar -> Vc.
			const float q0 = (edgeV[0].x - corner.x) * (edgeV[0].x - corner.x) +
			                 (edgeV[0].y - corner.y) * (edgeV[0].y - corner.y);
			const float q1 = (edgeV[1].x - corner.x) * (edgeV[1].x - corner.x) +
			                 (edgeV[1].y - corner.y) * (edgeV[1].y - corner.y);
			const P2 Vc = q0 <= q1 ? edgeV[0] : edgeV[1];
			const P2 Vfar = q0 <= q1 ? edgeV[1] : edgeV[0];
			float ux = Vc.x - Vfar.x, uy = Vc.y - Vfar.y;
			const float uLen = std::sqrt(ux * ux + uy * uy);
			if (uLen <= 1e-6f) continue;
			ux /= uLen; uy /= uLen;   // downstream along the thin river edge
			// endpoints already connect through leafExtension
			const float dfx = wrapDelta(Vc.x - main.pts.front().x), dfy = Vc.y - main.pts.front().y;
			const float dbx = wrapDelta(Vc.x - main.pts.back().x), dby = Vc.y - main.pts.back().y;
			if (dfx * dfx + dfy * dfy < 36.0f || dbx * dbx + dby * dby < 36.0f) continue;
			size_t nearI = 0;
			float nearD2 = 1e30f;
			for (size_t k = 0; k < main.pts.size(); ++k) {
				const float ex = wrapDelta(Vc.x - main.pts[k].x), ey = Vc.y - main.pts[k].y;
				const float d2 = ex * ex + ey * ey;
				if (d2 < nearD2) { nearD2 = d2; nearI = k; }
			}
			const P2& P0 = main.pts[nearI];
			const float dx = wrapDelta(Vc.x - P0.x), dy = Vc.y - P0.y;
			const float dist = std::sqrt(dx * dx + dy * dy);
			if (dist < 6.0f) continue;
			// Main index increases from source to mouth, so increasing index is
			// downstream. Attach downstream of the nearest point.
			const float attachAlong = (std::min)(22.0f, (std::max)(8.0f, dist * 0.75f));
			size_t sI = nearI;
			float travelled = 0.0f;
			while (sI + 1 < main.pts.size() && travelled < attachAlong) {
				const float sx = wrapDelta(main.pts[sI + 1].x - main.pts[sI].x);
				const float sy = main.pts[sI + 1].y - main.pts[sI].y;
				travelled += std::sqrt(sx * sx + sy * sy);
				++sI;
			}
			const P2& Pa = main.pts[sI == 0 ? 0 : sI - 1];
			const P2& Pb = main.pts[sI + 1 == main.pts.size() ? sI : sI + 1];
			float tx = wrapDelta(Pb.x - Pa.x), ty = Pb.y - Pa.y;
			const float tl = std::sqrt(tx * tx + ty * ty);
			if (tl <= 1e-6f) continue;
			tx /= tl; ty /= tl;   // downstream tangent at S
			// Attach on the main centreline: the connector narrows into the main
			// ribbon from inside it, so its full width stays over water (ending on
			// the bank spilled half the ribbon over land and showed as a pale fan).
			P2 S = main.pts[sI];
			if (sI < mainSections.size()) {
				const BankSection& ms = mainSections[sI];
				S = ms.centre;
			}
			// Start inside the thin river strip at its body width, run along the
			// edge to the corner, then bend to the bank heading downstream.
			const float overlap = (std::min)(kStockJoinOverlap, uLen * 0.4f);
			const P2 start{Vc.x - ux * overlap, Vc.y - uy * overlap};
			const P2 bendVc{Vc.x + ux * overlap, Vc.y + uy * overlap};
			const float chord = std::hypot(S.x - start.x, S.y - start.y);
			if (chord < 6.0f) continue;
			// The stock thin river dead-ends at Vc (the chain hex vertex), so the
			// EXE's mesh draws its wide dead-end flare there. Record Vc as a dock so
			// the water scene clips that flare (its wide greenish triangles are the
			// "green patches" beside a thin river at a mid-chain junction).
			if (stockDocks) stockDocks->push_back(Vc);
			const P2 C1 = bendVc;
			const P2 C2{S.x - tx * chord * 0.55f, S.y - ty * chord * 0.55f};
			RiverPath br;
			// No bank decal on the connector: the stock thin river's own decals and
			// the Great River's bank decals already meet here, a third overlapping
			// transition strip only darkened the junction.
			br.bankDecal = false;
			br.waterPriority = 2;
			const float s0 = sI < main.scale.size() ? main.scale[sI] : 1.0f;
			const float rootU = alongAt(main, sI);
			// The connector slopes from the stock thin river's level at the vertex
			// down to the main's surface at the merge (a short ramp, no step).
			const float zS = sI < main.zOverride.size() ? main.zOverride[sI] : RiverSurfaceZ(g, main.pts[sI]);
			// ~1.6 world units per station on the connector (stock density).
			const int steps = 44;
			for (int s = 0; s <= steps; ++s) {
				const float t = static_cast<float>(s) / steps;
				const float u = 1.0f - t;
				const float w0 = u * u * u, w1 = 3.0f * u * u * t, w2 = 3.0f * u * t * t, w3 = t * t * t;
				br.pts.push_back({w0 * start.x + w1 * C1.x + w2 * C2.x + w3 * S.x,
				                  w0 * start.y + w1 * C1.y + w2 * C2.y + w3 * S.y});
				const float ease = t * t * (3.0f - 2.0f * t);
				br.scale.push_back(kStockJoinScale + (s0 - kStockJoinScale) * ease);
				// Follow the terrain under the connector (as the main ribbon does)
				// so the land never pokes through it, then blend smoothly into the
				// main ribbon's surface over the last stretch of the merge.
				float zT = (std::max)(RiverTerrainZ(g, br.pts.back()), g.waterZ + 0.06f) + 0.08f;
				const float mergeT = BankSmooth((t - 0.55f) / 0.45f);
				br.zOverride.push_back(zT + (zS - zT) * mergeT);
				const float d = std::hypot(S.x - br.pts.back().x, S.y - br.pts.back().y);
				br.uvAlong.push_back(kStockJoinU + (rootU - kStockJoinU) * junction::endBlend(d, 8.0f));
			}
			usedThinEdges.insert(edgeKey);
			out.push_back(std::move(br));
		}
	};

	// Build one smooth chain path (with optional thin-river / water branches)
	// and append it to out. order is the tile sequence; baseScales per tile.
	auto makeChainPath = [&](const std::vector<size_t>& order, const std::vector<float>& baseScales,
	                         bool extendFront, bool extendBack, float uvFront,
	                         const P2* startOverride, std::vector<RiverPath>& out) {
		if (order.size() < 2) return;
		std::vector<P2> pts;
		std::vector<float> pscale;
		for (size_t i = 0; i < order.size(); ++i) {
			pts.push_back(i == 0 && startOverride ? *startOverride : centre[order[i]]);
			pscale.push_back(i < baseScales.size() ? baseScales[i] : 1.0f);
		}
		bool frontStock = false, backStock = false;
		bool frontWet = false, backWet = false;
		size_t frontReceiver = size_t(-1), backReceiver = size_t(-1);
		if (extendFront) {
			bool& waterEnd = frontWet;
			P2 downDir{0.0f, 0.0f};
			const P2 e = leafExtension(order.front(), order[1], waterEnd, &frontReceiver, frontStock, &downDir);
			if (!waterEnd && !frontStock) return;
			if (frontStock && stockDocks) stockDocks->push_back(e);
			const P2& leaf = centre[order.front()];
			if (waterEnd) {
				pts.insert(pts.begin(), e);
				pscale.insert(pscale.begin(), 1.0f);
			} else {
				// The thin river body is narrow (~8-9 units); 27.6 is the stock
				// mesh's dead-end flare. Start inside the strip at the body's
				// width (covering the stock fade and the end cut), keep the first
				// cut perpendicular to the thin river when the dock is not aligned
				// with the next station, and taper up to the Great River width.
				const float dx = wrapDelta(e.x - leaf.x), dy = e.y - leaf.y;
				const P2& nxt = centre[order[1]];
				// A thin river along the source tile's own border that ends at the
				// vertex shared with the next chain tile docks upstream of the leaf
				// centre; going through the centre would make a hairpin.
				const bool skipLeaf = dx * wrapDelta(nxt.x - leaf.x) + dy * (nxt.y - leaf.y) > 0.0f;
				const P2 target = skipLeaf ? nxt : leaf;
				const float tdx = wrapDelta(target.x - e.x), tdy = target.y - e.y;
				const float tl2 = std::sqrt(tdx * tdx + tdy * tdy);
				const bool haveDir = std::fabs(downDir.x) + std::fabs(downDir.y) > 0.5f;
				const bool aligned = haveDir && tl2 > 1e-6f &&
				    (tdx * downDir.x + tdy * downDir.y) / tl2 > 0.95f;
				if (skipLeaf) {
					pts.erase(pts.begin());
					pscale.erase(pscale.begin());
				}
				// Cover the stock river's fading end: the stock strip's alpha
				// fades near its end, so start the join well inside the strip at
				// the strip's own width instead of at the dock.
				const float overlap = (std::min)(kStockJoinOverlap, 0.5f * std::hypot(dx, dy));
				if (haveDir && overlap > 0.5f) {
					pts.insert(pts.begin(), P2{e.x - downDir.x * overlap, e.y - downDir.y * overlap});
					pscale.insert(pscale.begin(), kStockJoinScale);
				}
				pts.insert(pts.begin(), e);
				pscale.insert(pscale.begin(), kStockJoinScale);
				if (haveDir && !aligned) {
					pts.insert(pts.begin() + 1, P2{e.x + downDir.x * 12.0f, e.y + downDir.y * 12.0f});
					pscale.insert(pscale.begin() + 1, kStockJoinScale);
				}
			}
		}
		if (extendBack) {
			bool& waterEnd = backWet;
			const P2 e = leafExtension(order.back(), order[order.size() - 2], waterEnd, &backReceiver, backStock, nullptr);
			if (!waterEnd && !backStock) return;
			if (backStock && stockDocks) stockDocks->push_back(e);
			const P2& leaf = centre[order.back()];
			const float dx = wrapDelta(e.x - leaf.x), dy = e.y - leaf.y;
			const float l = std::sqrt(dx * dx + dy * dy);
			if (!waterEnd) {
				const size_t base = pscale.size() >= order.size() ? pscale.size() - order.size() : 0;
				pscale[base + order.size() - 1] = kUpstreamLeafScale;
				if (order.size() >= 2)
					pscale[base + order.size() - 2] = (std::min)(pscale[base + order.size() - 2], kUpstreamPrevScale);
			}
			if (!waterEnd && l > kUpstreamTaperStop + 4.0f) {
				const P2 mid{leaf.x + dx / l * kUpstreamTaperStop, leaf.y + dy / l * kUpstreamTaperStop};
				pts.push_back(mid);
				pscale.push_back(kUpstreamTipScale);
				pts.push_back(e);
				pscale.push_back(backStock ? kStockJoinScale : 0.06f);
			} else {
				pts.push_back(e);
				pscale.push_back(waterEnd ? 1.0f : (backStock ? kStockJoinScale : 0.06f));
			}
		}
		if (pts.size() < 2) return;
		// Estuary flare: at a sea/lake mouth (backWet) widen the last stretch smoothly
		// from the river width to kMouthFlareScale, so the ribbon opens into the sea.
		for (int end = 0; end < 2; ++end) {
			if (!(end ? backWet : frontWet)) continue;
			float dist = 0.0f;
			for (size_t k = 0; k < pts.size(); ++k) {
				const size_t j = end ? pts.size() - 1 - k : k;
				if (k) {
					const size_t prev = end ? j + 1 : j - 1;
					const float dx = wrapDelta(pts[prev].x - pts[j].x), dy = pts[prev].y - pts[j].y;
					dist += std::sqrt(dx * dx + dy * dy);
				}
				const float t = 1.0f - (std::min)(1.0f, dist / kMouthFlareLen);
				const float sm = t * t * (3.0f - 2.0f * t);
				pscale[j] *= 1.0f + (kMouthFlareScale - 1.0f) * sm;
			}
		}
		// Smooth in a continuous local frame. Without this, a chain crossing the
		// wrap seam is interpolated across the entire map instead of across the
		// seam. Keep the unwrapped coordinates for mesh/UV continuity.
		for (size_t i = 1; i < pts.size(); ++i)
			pts[i].x = pts[i - 1].x + wrapDelta(pts[i].x - pts[i - 1].x);
		std::vector<P2> smoothPts;
		std::vector<float> smoothScales;
		Chaikin(pts, pscale, 2, smoothPts, smoothScales);
		// Station density close to the stock thin-river mesh (~1.6-1.8 world
		// units per station): steps 10 on the smoothed control points of a chain.
		RiverPath mainPath = SampleSmooth(smoothPts, smoothScales, 10);
		mainPath.frontWater = frontWet;
		mainPath.backWater = backWet;
		mainPath.frontReceiver = frontReceiver;
		mainPath.backReceiver = backReceiver;
		const std::set<size_t> receivers{frontReceiver, backReceiver};
		const auto wetCells = BuildGreatHexes(recs, w, h, g, false, &receivers);
		mainPath.waterPriority = startOverride ? 1 : 0;
		{
			const size_t np = mainPath.pts.size();
			std::vector<float> arc(np, 0.0f);
			for (size_t k = 1; k < np; ++k) {
				const float dx = wrapDelta(mainPath.pts[k].x - mainPath.pts[k - 1].x);
				const float dy = mainPath.pts[k].y - mainPath.pts[k - 1].y;
				arc[k] = arc[k - 1] + std::sqrt(dx * dx + dy * dy);
			}
			const float total = arc.empty() ? 0.0f : arc.back();
			for (float s : arc) {
				const float t = total > 1e-6f ? s / total : 0.0f;
				const float a = extendFront ? 0.48f : uvFront;
				float u = a + (0.72f - a) * t;
				if (extendFront) {
					const float endU = frontStock ? kStockJoinU : (frontWet ? 1.0f : 0.0f);
					u += (endU - u) * junction::endBlend(s, frontWet ? kWaterEndFade : kStockJoinOverlap);
				}
				if (extendBack) {
					const float endU = backStock ? kStockJoinU : (backWet ? 1.0f : 0.0f);
					u += (endU - u) * junction::endBlend(total - s, backWet ? kWaterEndFade : kStockJoinOverlap);
				}
				mainPath.uvAlong.push_back(u);
			}
			// Lower the inland surface relative to the unmodified terrain profile.
			const size_t npz = mainPath.pts.size();
			std::vector<float> tz(npz, 0.0f), smooth(npz, 0.0f);
			for (size_t k = 0; k < npz; ++k) tz[k] = RiverTerrainZ(g, mainPath.pts[k]);
			const float halfWin = 24.0f;
			for (size_t k = 0; k < npz; ++k) {
				float sum = 0.0f;
				size_t cnt = 0;
				for (size_t j = k; j < npz && arc[j] - arc[k] <= halfWin; ++j) { sum += tz[j]; ++cnt; }
				for (size_t j = k; j-- > 0 && arc[k] - arc[j] <= halfWin;) { sum += tz[j]; ++cnt; }
				smooth[k] = cnt ? sum / static_cast<float>(cnt) : tz[k];
			}
			for (size_t k = 0; k < npz; ++k) {
				float z = (std::max)(smooth[k] - kMainBankDrop, g.waterZ + kWaterLift) + kRiverSurfaceBias;
				// Meet open water at its level and keep uncarved stock docks clear.
				auto blendEnd = [&](float distance, bool wet, bool stock) {
					if (!wet && !stock) return;
					const float target = wet ? g.waterZ + kMouthEndLift : (std::max)(tz[k], g.waterZ + 0.06f) + 0.08f;
					z += (target - z) * junction::endBlend(distance, wet ? kMouthFlareLen : kStockJoinOverlap);
				};
				blendEnd(arc[k], frontWet, frontStock);
				blendEnd(total - arc[k], backWet, backStock);
				mainPath.zOverride.push_back(z);
			}
			// The bed stops at the feature boundary. Keep the uncarved portions
			// of dock and mouth extensions clear, easing back to the inland level.
			for (size_t k = 0; k < npz; ++k) {
				const P2& p = mainPath.pts[k];
				const float x = std::round((p.x + g.ox) / g.sx) * g.sx - g.ox;
				const float y = std::round((p.y + g.oy) / g.sy) * g.sy - g.oy;
				if (InGreatTile(cells, x, y) || tz[k] <= g.waterZ) continue;
				if (InGreatTile(wetCells, x, y)) continue;
				const float clearance = tz[k] + 0.08f;
				auto lift = [&](size_t j) {
					const float limit = clearance - 0.12f * std::fabs(arc[j] - arc[k]);
					mainPath.zOverride[j] = (std::max)(mainPath.zOverride[j], limit);
				};
				for (size_t j = k; j < npz && arc[j] - arc[k] <= halfWin; ++j) lift(j);
				for (size_t j = k; j-- > 0 && arc[k] - arc[j] <= halfWin;) lift(j);
			}
		}
		// Reconnect surviving thin rivers that end at a vertex of the chain:
		// each gets a tapered connector from the thin-river end into the main
		// ribbon, heading downstream along the main bank.
		for (size_t oi = 0; oi < order.size(); ++oi) {
			const size_t ti = order[oi];
			addThinRiverBranches(mainPath, ti, out);
		}
		out.push_back(std::move(mainPath));
	};

	size_t chainNo = 0;
	for (size_t start = 0; start < n; ++start) {
		if (!great[start] || seen[start]) continue;
		std::vector<size_t> comp;
		std::vector<size_t> stack(1, start);
		seen[start] = 1;
		while (!stack.empty()) {
			const size_t cur = stack.back();
			stack.pop_back();
			comp.push_back(cur);
			for (int d = 0; d < 6; ++d) {
				const int32_t j = adj[cur * 6 + d];
				if (j < 0) continue;
				const size_t k = static_cast<size_t>(j);
				if (!seen[k]) { seen[k] = 1; stack.push_back(k); }
			}
		}
		if (comp.size() < 2) continue;
		auto degreeOf = [&](size_t tile) {
			int dg = 0;
			for (int d = 0; d < 6; ++d) if (adj[tile * 6 + d] >= 0) ++dg;
			return dg;
		};
		// Mouth: prefer a chain endpoint next to a large water body. Falling back
		// to an interior tile used to leave the far end of the stem unrendered
		// (a wide river ending on land, or a legacy Y whose arms vanished).
		size_t mouth = n;
		for (const size_t tile : comp)
			if (degreeOf(tile) <= 1 && hasBigWater(tile)) { mouth = tile; break; }
		if (mouth == n)
			for (const size_t tile : comp)
				if (hasBigWater(tile)) { mouth = tile; break; }
		if (mouth == n) {
			RNote("Great River: chain of %zu tile(s) is not drawn: no outlet water next to its plots", comp.size());
			continue;
		}
		std::vector<int64_t> parent(n, -2);
		std::vector<int> dist(n, -1);
		std::vector<size_t> queue(1, mouth);
		parent[mouth] = -1;
		dist[mouth] = 0;
		for (size_t qi = 0; qi < queue.size(); ++qi) {
			const size_t u = queue[qi];
			for (int d = 0; d < 6; ++d) {
				const int32_t j = adj[u * 6 + d];
				if (j < 0) continue;
				const size_t v = static_cast<size_t>(j);
				if (dist[v] >= 0) continue;
				dist[v] = dist[u] + 1;
				parent[v] = static_cast<int64_t>(u);
				queue.push_back(v);
			}
		}
		// Upstream sources: chain endpoints that touch a surviving thin river.
		// A source tile from the middle of the chain is not an endpoint: picking
		// one left the remaining tiles of the chain unrendered.
		std::vector<size_t> sources;
		std::vector<size_t> fallback;
		for (const size_t tile : comp) {
			if (tile == mouth || degreeOf(tile) > 1) continue;
			if (hasStockDock(tile)) sources.push_back(tile);
			else fallback.push_back(tile);
		}
		if (sources.empty()) {
			// The Lua generator keeps one thin-river edge at the upstream end of
			// every chain, but that edge can sit on the far side of the vertex
			// without touching a chain plot. Drawing nothing leaves half a Great
			// River missing from the map: draw the stem from the endpoint anyway;
			// it fades in at the first plot centre instead of docking to a stock edge.
			sources = fallback;
			if (!sources.empty())
				RNote("Great River: chain of %zu tile(s) has no stock river edge at its upstream end; drawing its stem with a faded source", comp.size());
		}
		if (sources.empty()) {
			RNote("Great River: chain of %zu tile(s) is not drawn: no upstream endpoint", comp.size());
			continue;
		}
		++chainNo;
		std::stable_sort(sources.begin(), sources.end(), [&](size_t a, size_t b) { return dist[a] > dist[b]; });
		const size_t pathsBefore = paths.size();
		float zMin = 1e30f, zMax = -1e30f;
		for (size_t source : sources) {
			const bool stockSource = hasStockDock(source);
			std::vector<size_t> order;
			for (int64_t cur = static_cast<int64_t>(source); cur >= 0; cur = parent[static_cast<size_t>(cur)])
				order.push_back(static_cast<size_t>(cur));
			if (order.size() >= 2)
			{
				// Taper from the thin river's body width at the source to the full
				// Great River width over about 1.5 tiles (leaf 0.72, next 0.88).
				std::vector<float> bs(order.size(), 1.0f);
				bs[0] = kUpstreamLeafScale;
				if (order.size() > 1) bs[1] = kUpstreamPrevScale;
				makeChainPath(order, bs, stockSource, true, 0.0f, nullptr, paths);
			}
		}
		for (size_t pi = pathsBefore; pi < paths.size(); ++pi)
			for (float z : paths[pi].zOverride) { zMin = (std::min)(zMin, z); zMax = (std::max)(zMax, z); }
		if (zMin > zMax) { zMin = zMax = 0.0f; }
		RNote("Great River: chain %zu tiles=%zu mouth=(%u,%u) source=(%zu,%zu) stock_dock=%d stems=%zu paths=%zu surface=[%.2f,%.2f] waterZ=%.2f",
		      chainNo, comp.size(), static_cast<unsigned>(mouth % w), static_cast<unsigned>(mouth / w),
		      static_cast<size_t>(sources[0] % w), static_cast<size_t>(sources[0] / w),
		      (int)hasStockDock(sources[0]), sources.size(), paths.size() - pathsBefore, zMin, zMax, g.waterZ);
	}

	// ---- Unified river network, part 1: the thin rivers -------------------
	// Every surviving thin-river edge (each plot's own W/NW/NE bits) becomes a
	// RiverPath of the same representation as the Great River stems, so the
	// mesher draws thin rivers and the Great River in one mesh from one
	// topology. Corner vertices are the shared hex corners (centroids of the
	// three plot centres), the same geometry the stock river mesh follows at
	// the thin-river body width (~8.8 world units = 0.55 of the Great River
	// width). Chains are split at every junction (corner of degree != 2).
	if (includeThinRivers) {
		std::vector<P2> tnodes;
		std::map<std::pair<long long, long long>, int> nodeMap;
		auto nodeOf = [&](const P2& p) {
			const long long kx = static_cast<long long>(std::llround(static_cast<double>(p.x) * 100.0));
			const long long ky = static_cast<long long>(std::llround(static_cast<double>(p.y) * 100.0));
			const std::pair<long long, long long> key(kx, ky);
			const auto it = nodeMap.find(key);
			if (it != nodeMap.end()) return it->second;
			const int id = static_cast<int>(tnodes.size());
			tnodes.push_back(p);
			nodeMap[key] = id;
			return id;
		};
		struct ThinEdge { int a, b; };
		std::vector<ThinEdge> tedges;
		for (size_t idx = 0; idx < n; ++idx) {
			if (!(recs[idx].known & SrvFeed::kPlotKnownRiverEdges)) continue;
			const uint8_t bits = recs[idx].riverEdges;
			if (!bits) continue;
			for (int d = 0; d < 3; ++d) {
				if (!(bits & (1u << d))) continue;
				size_t j;
				if (!plotNeighbour(idx, d, j)) continue;
				P2 v[2];
				if (sharedEdgeVertices(idx, j, v) != 2) continue;
				const int a = nodeOf(v[0]), b = nodeOf(v[1]);
				if (a != b) tedges.push_back({a, b});
			}
		}
		std::vector<std::vector<int>> tadj(tnodes.size());
		for (int e = 0; e < static_cast<int>(tedges.size()); ++e) {
			tadj[tedges[e].a].push_back(e);
			tadj[tedges[e].b].push_back(e);
		}
		std::vector<uint8_t> tused(tedges.size(), 0);
		auto walkThin = [&](int start) {
			std::vector<P2> pts;
			int cur = start;
			pts.push_back(tnodes[cur]);
			for (;;) {
				int next = -1;
				for (int e : tadj[cur]) if (!tused[e]) { next = e; break; }
				if (next < 0) break;
				tused[next] = 1;
				const int other = tedges[next].a == cur ? tedges[next].b : tedges[next].a;
				pts.push_back(tnodes[other]);
				if (other == start || tadj[other].size() != 2) break;
				cur = other;
			}
			return pts;
		};
		auto emitThin = [&](const std::vector<P2>& cornersIn) {
			if (cornersIn.size() < 2) return;
			// Calibrated against the stock thin-river mesh (stock-river dump):
			// station spacing 1.63-1.8, body half width 1.3-4.6 (median ~3) with a
			// gentle width wave, mouth flare from half width 12.55 decaying over
			// ~40 stations, source taper to half width 1.0 in the last 10 stations,
			// u1 0 -> 0.5 over 38 stations, 0.5 body, 0.5 -> 1 over the last 10,
			// u0 = arc length * 0.0111 from the mouth, v0 across 0.5 +-
			// (0.102 + 0.0395 * half), surface = running min of the terrain from the
			// source down to the mouth.
			std::vector<P2> corners = cornersIn;
			// Orient mouth (low ground) -> source (high ground).
			if (RiverTerrainZ(g, corners.front()) > RiverTerrainZ(g, corners.back()))
				std::reverse(corners.begin(), corners.end());
			std::vector<P2> chPts;
			std::vector<float> chScales;
			Chaikin(corners, std::vector<float>(corners.size(), 1.0f), 2, chPts, chScales);
			const RiverPath sm = SampleSmooth(chPts, chScales, 6);
			std::vector<P2> pts = ResampleUniform(sm.pts, 1.66f);
			if (pts.size() < 2) return;
			const size_t np = pts.size();
			std::vector<float> arc(np, 0.0f);
			for (size_t k = 1; k < np; ++k)
				arc[k] = arc[k - 1] + std::hypot(pts[k].x - pts[k - 1].x, pts[k].y - pts[k - 1].y);
			const float total = arc.back();
			const bool realMouth = RiverTerrainZ(g, pts.front()) <= g.waterZ + 0.6f;
			std::vector<float> tz(np), runZ(np);
			for (size_t k = 0; k < np; ++k) tz[k] = RiverTerrainZ(g, pts[k]);
			float run = 1e30f;
			for (size_t k = np; k-- > 0;) {
				if (tz[k] < run) run = tz[k];
				runZ[k] = run;
			}
			const size_t downCount = (std::min)(static_cast<size_t>(10), np - 1);
			const size_t upCount = (std::min)(static_cast<size_t>(38), np - 1 - downCount);
			RiverPath rp;
			rp.waterPriority = 3;
			rp.bankDecal = false;
			rp.pts = pts;
			for (size_t k = 0; k < np; ++k) {
				const float s = arc[k];
				float hw = 3.0f + 1.15f * std::sin(s / 17.0f + 0.5f) + 0.55f * std::sin(s / 7.3f + 1.1f);
				hw = (std::max)(1.3f, (std::min)(4.6f, hw));
				if (realMouth) hw += (12.55f - hw) * std::exp(-s / 26.0f);
				// Source end: taper to the stock width 1.0 over the last ~16.5 units.
				const float srcTaper = BankSmooth((total - s) / 16.5f);
				hw = 1.0f + (hw - 1.0f) * srcTaper;
				// A chain that ends at the Great River keeps its body width right
				// up to the dock (the stock thin river does the same before its
				// dead-end flare); the connector starts at that same width.
				rp.scale.push_back(hw / kRibbonHalfWidth);
				float u1;
				if (np <= 12) u1 = static_cast<float>(k) / static_cast<float>(np - 1);
				else if (upCount > 0 && k <= upCount) u1 = 0.5f * static_cast<float>(k) / static_cast<float>(upCount);
				else if (k + downCount >= np)
					u1 = 0.5f + 0.5f * static_cast<float>(k - (np - 1 - downCount)) / static_cast<float>(downCount);
				else u1 = 0.5f;
				// AppendRibbon stores 1 - uvAlong into uv1.x.
				rp.uvAlong.push_back(1.0f - (std::max)(0.0f, (std::min)(1.0f, u1)));
				rp.zOverride.push_back(runZ[k]);
			}
			paths.push_back(std::move(rp));
		};
		for (size_t ni = 0; ni < tnodes.size(); ++ni)
			if (tadj[ni].size() != 2) {
				for (;;) {
					bool has = false;
					for (int e : tadj[ni]) if (!tused[e]) { has = true; break; }
					if (!has) break;
					const auto pts = walkThin(static_cast<int>(ni));
					emitThin(pts);
				}
			}
		for (size_t e = 0; e < tedges.size(); ++e)
			if (!tused[e]) {
				const auto pts = walkThin(tedges[e].a);
				emitThin(pts);
			}
	}

	if (const char* dumpPath = std::getenv("SP_GR_DUMP")) {
		if (FILE* f = std::fopen(dumpPath, "wb")) {
			std::fprintf(f, "{\"paths\":[\n");
			for (size_t pi = 0; pi < paths.size(); ++pi) {
				const RiverPath& rp = paths[pi];
				std::fprintf(f, "{\"prio\":%d,\"bank\":%d,\"pts\":[", rp.waterPriority, (int)rp.bankDecal);
				for (size_t k = 0; k < rp.pts.size(); ++k) {
					const float z = k < rp.zOverride.size() ? rp.zOverride[k] : 0.0f;
					const float sc = k < rp.scale.size() ? rp.scale[k] : 1.0f;
					std::fprintf(f, "%s[%.2f,%.2f,%.4f,%.3f]", k ? "," : "", rp.pts[k].x, rp.pts[k].y, sc, z);
				}
				std::fprintf(f, "]}%s\n", pi + 1 < paths.size() ? "," : "");
			}
			std::fprintf(f, "]}\n");
			std::fclose(f);
		}
	}
}

inline void BuildMesh(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                      const c5r::heightfield::HeightGrid& g, c5r::water::Mesh& out,
                      std::vector<P2>* stockDocks = nullptr, std::vector<uint32_t>* mainStations = nullptr,
                      std::vector<std::pair<P2, P2>>* connectors = nullptr)
{
	out = c5r::water::Mesh();
	// Unified river network: thin rivers are generated by the same generator as the
	// Great River (waterPriority 3) and drawn in the same mesh; the stock EXE river
	// mesh is not drawn. SP_UNIFIED_RIVERS=0 falls back to the old two-mesh mode.
	const bool unified = UnifiedRiversEnabled();
	RNote("Great River: thin rivers: %s (SP_UNIFIED_RIVERS=%d)", unified ? "EXE strips appended to the unified mesh" : "stock EXE mesh kept alongside", (int)unified);
	std::vector<RiverPath> paths;
	// Thin rivers are the EXE's own strips (appended by AppendStockThinRiverMesh in unified mode).
	BuildPaths(recs, n, w, h, g, paths, stockDocks, false);
	std::stable_sort(paths.begin(), paths.end(), [](const RiverPath& a, const RiverPath& b) {
		return a.waterPriority < b.waterPriority;
	});
	junction::Coverage coverage;
	for (const RiverPath& rp : paths)
	{
		const auto sections = BuildBankSections(rp, g);
		if (mainStations && rp.waterPriority <= 1) mainStations->push_back(static_cast<uint32_t>(sections.size()));
		if (connectors && rp.waterPriority == 2 && rp.pts.size() >= 2) connectors->push_back({rp.pts.front(), rp.pts.back()});
		if (rp.waterPriority == 0) {
			const auto weights = JunctionBankWeights(rp, sections, paths);
			AppendRibbon(out, coverage, rp, sections, &weights, nullptr, false);
		} else {
			AppendRibbon(out, coverage, rp, sections, nullptr, nullptr, false);
		}
	}
	if (!out.ib.empty()) {
		out.stride = 32;
		out.indexFormat = DXGI_FORMAT_R32_UINT;
		c5r::water::Mesh::Draw d;
		d.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
		d.indexCount = static_cast<uint32_t>(out.ib.size() / 4);
		d.pass = 4;
		out.draws.push_back(d);
	}
}

// Unified network: append the EXE's own thin-river strips (the output of its river pipeline,
// 32-byte vertices, pass 4) to our generated Great River mesh, so one mesh carries the whole
// network. At docks, collapse the obsolete dead-end flare under the connector.
// Like the old weld's kept strips, each vertex is made opaque (uv1.x >= 0.5, the body value of
// river_alpha_new) and kept above the ground under it: the stock fade-in zone (uv1.x < 0.5)
// reads as translucent green terrain in our mesh and the stock z can sit under the terrain.
inline size_t AppendStockThinRiverMesh(c5r::water::Mesh& mesh, const c5r::water::Mesh& stock,
                                       const c5r::heightfield::HeightGrid& g, const std::vector<P2>& docks)
{
	if (mesh.vb.empty() || mesh.ib.empty()) return 0;
	if (stock.vb.empty() || stock.ib.empty() || stock.stride != 32) return 0;
	if (mesh.stride != 32 || mesh.indexFormat != 42) return 0;
	const size_t nV = stock.vb.size() / 32;
	const float* sv = reinterpret_cast<const float*>(stock.vb.data());
	// Stock cross sections are vertex pairs. U rises from 0 at the broad
	// cap to 0.5 at the body. Match the neck, not the displaced cap tip.
	std::vector<float> widths(nV, 1.0f);
	for (size_t i = 0; i + 1 < nV; i += 2) {
		if (sv[i * 8 + 5] > 0.001f || docks.empty()) continue;
		size_t end = i;
		while (end + 3 < nV && sv[(end + 2) * 8 + 5] > sv[end * 8 + 5] &&
		       sv[end * 8 + 5] < 0.5f) end += 2;
		if (end == i || sv[end * 8 + 5] < 0.49f) continue;
		float best = 18.0f;
		size_t neck = i;
		for (size_t j = i; j <= end; j += 2) {
			const float* a = sv + j * 8;
			if (a[5] < 0.32f) continue;
			for (const auto& dock : docks) {
				const float d = std::hypot((a[0]+a[8])*0.5f-dock.x, (a[1]+a[9])*0.5f-dock.y);
				if (d < best) { best = d; neck = j; }
			}
		}
		if (neck == i) continue;
		for (size_t j = i; j < neck; j += 2)
			widths[j] = widths[j+1] = BankSmooth(1.0f - float(neck-j) / 12.0f);
		i = end - 2;
	}
	auto groundZ = [&](float x, float y) -> float {
		if (g.h.empty() || g.samplesX == 0) return -1e30f;
		int c = static_cast<int>(std::lround((x + g.ox) / g.sx));
		const int r = static_cast<int>(std::lround((y + g.oy) / g.sy));
		if (r < 0 || r >= static_cast<int>(g.samplesY)) return g.waterZ;
		if (g.wrapX) { const int n = static_cast<int>(g.samplesX); c = ((c % n) + n) % n; }
		if (c < 0 || c >= static_cast<int>(g.samplesX)) return g.waterZ;
		return static_cast<float>(g.h[static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c)]) * (1.0f / 255.0f) * g.sz;
	};
	const uint32_t baseVertex = static_cast<uint32_t>(mesh.vb.size() / 32);
	std::vector<float> vbuf(nV * 8);
	for (size_t i = 0; i < nV; ++i) {
		float* o = vbuf.data() + i * 8;
		const float* in = sv + i * 8;
		std::memcpy(o, in, 32);
		if (widths[i] < 1.0f) {
			const float* other = sv + (i ^ 1) * 8;
			for (int k = 0; k < 3; ++k)
				o[k] += (other[k] - in[k]) * (0.5f * (1.0f - widths[i]));
		}
		if (o[5] < 0.5f) o[5] = 0.5f;                       // uv1.x: opaque body value
		const float gz = groundZ(o[0], o[1]) + 0.12f;
		if (gz > -1e20f && o[2] < gz) o[2] = gz;            // stay above the terrain
	}
	const uint8_t* vp = reinterpret_cast<const uint8_t*>(vbuf.data());
	mesh.vb.insert(mesh.vb.end(), vp, vp + vbuf.size() * 4);
	const bool idx16 = stock.indexFormat == 57;
	const size_t nidx = idx16 ? stock.ib.size() / 2 : stock.ib.size() / 4;
	mesh.ib.reserve(mesh.ib.size() + nidx * 4);
	for (size_t i = 0; i < nidx; ++i) {
		uint32_t v = 0;
		if (idx16) { uint16_t t = 0; std::memcpy(&t, stock.ib.data() + i * 2, 2); v = t; }
		else std::memcpy(&v, stock.ib.data() + i * 4, 4);
		v += baseVertex;
		const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
		mesh.ib.insert(mesh.ib.end(), p, p + 4);
	}
	for (auto& d : mesh.draws) d.indexCount = static_cast<uint32_t>(mesh.ib.size() / 4);
	return nV;
}

// Offline development snapshot: writes the real map inputs the local weld and
// mouth work need next to server.exe:
//   river-snapshot-latest.json   grid meta + every generated path section
//                                (main stems and connectors; thin rivers come from
//                                the separate stock-river dump next to it)
//   river-snapshot-latest.bin    terrain heights (uint16, every 2nd sample)
// Called from updateGreatRiver on a new load / mask change only.
inline bool WriteRiverSnapshot(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                               const c5r::heightfield::HeightGrid& g, uint32_t tag)
{
	if (!recs || !g.h.size() || !g.samplesX || !g.samplesY) return false;
	wchar_t exePath[MAX_PATH] = {};
	const DWORD en = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	if (en == 0 || en >= MAX_PATH) return false;
	std::wstring dir(exePath, en);
	const size_t slash = dir.find_last_of(L"\\/");
	if (slash == std::wstring::npos) return false;
	dir.resize(slash);
	const std::wstring jpath = dir + L"\\river-snapshot-latest.json";
	const std::wstring bpath = dir + L"\\river-snapshot-latest.bin";
	const uint32_t st = 2;
	{
		FILE* f = nullptr;
		if (_wfopen_s(&f, bpath.c_str(), L"wb") != 0 || !f) return false;
		for (uint32_t r = 0; r < g.samplesY; r += st)
			for (uint32_t c = 0; c < g.samplesX; c += st) {
				const uint16_t v = g.h[g.index(c, r)];
				fwrite(&v, 2, 1, f);
			}
		fclose(f);
	}
	std::vector<RiverPath> paths;
	BuildPaths(recs, n, w, h, g, paths, nullptr, false);
	FILE* f = nullptr;
	if (_wfopen_s(&f, jpath.c_str(), L"wb") != 0 || !f) return false;
	fprintf(f, "{\n\"tag\":%u,\"stride\":%u,\"mapW\":%u,\"mapH\":%u,\"samplesX\":%u,\"samplesY\":%u,",
	        tag, st, w, h, g.samplesX, g.samplesY);
	fprintf(f, "\"sx\":%.6f,\"sy\":%.6f,\"sz\":%.6f,\"ox\":%.6f,\"oy\":%.6f,\"waterZ\":%.6f,\"wrapX\":%d,\"terrainBytes\":%zu,\n\"paths\":[\n",
	        g.sx, g.sy, g.sz, g.ox, g.oy, g.waterZ, (int)g.wrapX, g.h.size() * 2);
	for (size_t pi = 0; pi < paths.size(); ++pi) {
		const RiverPath& rp = paths[pi];
		const auto sec = BuildBankSections(rp, g);
		fprintf(f, "{\"prio\":%d,\"bank\":%d,\"pts\":[", rp.waterPriority, (int)rp.bankDecal);
		for (size_t k = 0; k < sec.size(); ++k)
			fprintf(f, "%s[%.3f,%.3f,%.4f,%.4f,%.4f,%.4f]", k ? "," : "", sec[k].centre.x, sec[k].centre.y,
			        sec[k].scale, sec[k].surfaceZ, sec[k].leftFactor, sec[k].rightFactor);
		fprintf(f, "]}%s\n", pi + 1 < paths.size() ? "," : "");
	}
	fprintf(f, "]}\n");
	fclose(f);
	return true;
}

// Carve underneath the same cross sections as the ribbon. The submerged bed
// is shallow; the visible shoulder rises from the ribbon edge to the original
// terrain at the outer radius.
inline bool CarveChannel(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                         c5r::heightfield::HeightGrid& g, const std::vector<int>* mainStarts = nullptr)
{
	if (!recs || w == 0 || h == 0 || n != static_cast<size_t>(w) * h || g.h.empty() ||
	    g.samplesX == 0 || g.samplesY == 0 || g.sx <= 0.0f || g.sy <= 0.0f || g.sz <= 0.0f)
		return false;
	// The channel is cut into the Great River plots only. A chain that bends
	// around a foreign tile (a forest, a hill, a non-feature plot) used to sink
	// that tile's ground under its river, leaving a teal pond where the sea
	// plane showed through the lowered forest floor.
	const std::vector<GreatHex> cells = BuildGreatHexes(recs, w, h, g, false);
	// Inside a Great River hex, or within 'margin' world units of one. The outer
	// bank slope is allowed to continue a little into the neighbouring tile so
	// the bank does not end in a cliff along hex edges.
	auto inOrNearGreatTile = [&](float px, float py, float margin) {
		for (const GreatHex& cell : cells) {
			if (px < cell.minx - margin || px > cell.maxx + margin || py < cell.miny - margin || py > cell.maxy + margin) continue;
			bool closeEnough = true;
			for (int e = 0; e < 6; ++e) {
				const P2& a = cell.c[e];
				const P2& b = cell.c[(e + 1) % 6];
				const float ex = b.x - a.x, ey = b.y - a.y;
				const float len = std::sqrt(ex * ex + ey * ey);
				const float side = ex * (py - a.y) - ey * (px - a.x);
				if (side < -margin * len) { closeEnough = false; break; }
			}
			if (closeEnough) return true;
		}
		return false;
	};
	std::vector<RiverPath> paths;
	BuildPaths(recs, n, w, h, g, paths);
	if (paths.empty()) return false;

	struct Seg { BankSection a, b; bool mouth; };
	std::set<size_t> receivers;
	for (const auto& path : paths) {
		if (path.frontWater) receivers.insert(path.frontReceiver);
		if (path.backWater) receivers.insert(path.backReceiver);
	}
	const auto wetCells = BuildGreatHexes(recs, w, h, g, false, &receivers);
	std::vector<Seg> segs;
	float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
	int mainIdx = 0;
	for (const RiverPath& rp : paths) {
		// Only the Great River stems (and wide branches) are carved. The short
		// connector ribbons that merge into the main at a tributary dock are not:
		// their END overlaps the main stem and carving along them left a triangular
		// dip in the terrain at every junction. The local weld patch will reuse the
		// main channel's own bed at the junction instead.
		if (rp.waterPriority > 1) continue;
		const auto sections = BuildBankSections(rp, g);
		int start = 0;
		if (mainStarts && mainIdx < static_cast<int>(mainStarts->size())) {
			start = (std::max)(0, (std::min)((*mainStarts)[mainIdx], static_cast<int>(sections.size()) - 1));
		}
		++mainIdx;
		for (size_t i = static_cast<size_t>(start); i + 1 < sections.size(); ++i) {
			const P2& a = sections[i].centre;
			const P2& b = sections[i + 1].centre;
			const bool mouth = (rp.frontWater && std::hypot(a.x - sections.front().centre.x, a.y - sections.front().centre.y) < kMouthFlareLen) ||
			                   (rp.backWater && std::hypot(b.x - sections.back().centre.x, b.y - sections.back().centre.y) < kMouthFlareLen);
			segs.push_back({sections[i], sections[i + 1], mouth});
			minx = (std::min)(minx, (std::min)(a.x, b.x));
			maxx = (std::max)(maxx, (std::max)(a.x, b.x));
			miny = (std::min)(miny, (std::min)(a.y, b.y));
			maxy = (std::max)(maxy, (std::max)(a.y, b.y));
		}
	}
	if (segs.empty()) return false;
	// The loop also fills the old thin-river trough (below the sea plane) inside the
	// Great River plots: it reaches wider than the bank slope.
	static const float kTroughFillBand = 60.0f;
	minx -= kTroughFillBand; maxx += kTroughFillBand;
	miny -= kTroughFillBand; maxy += kTroughFillBand;
	const int c0 = std::max(0, static_cast<int>(std::floor((minx + g.ox) / g.sx)) - 1);
	const int c1 = std::min(static_cast<int>(g.samplesX) - 1, static_cast<int>(std::ceil((maxx + g.ox) / g.sx)) + 1);
	const int r0 = std::max(0, static_cast<int>(std::floor((miny + g.oy) / g.sy)) - 1);
	const int r1 = std::min(static_cast<int>(g.samplesY) - 1, static_cast<int>(std::ceil((maxy + g.oy) / g.sy)) + 1);
	bool changed = false;
	// ---- Repair the old EXE thin-river valley inside the Great River plots ----
	// The map's terrain was generated with a thin river there: its valley/painted
	// flood-plain material (green patches) and shallow carve stay behind after the
	// thin river is replaced by the Great River. Inside every Great River hex, away
	// from our own bank slope, restore the samples to the tile's normal ground
	// material and height (taken from the parts of the tile far from the river).
	auto distToRiver = [&](float px, float py) {
		float dmin2 = 1e30f;
		for (const Seg& sg : segs) {
			const P2& a = sg.a.centre; const P2& b = sg.b.centre;
			const float dx = b.x - a.x, dy = b.y - a.y;
			const float dd = dx * dx + dy * dy;
			float t = dd > 1e-9f ? ((px - a.x) * dx + (py - a.y) * dy) / dd : 0.0f;
			t = (std::min)(1.0f, (std::max)(0.0f, t));
			const float ex = a.x + t * dx - px, ey = a.y + t * dy - py;
			const float d2 = ex * ex + ey * ey;
			if (d2 < dmin2) dmin2 = d2;
		}
		return std::sqrt(dmin2);
	};
	const bool haveMat = g.mat.size() == g.h.size();
	for (uint32_t ty = 0; ty < h; ++ty) {
		for (uint32_t tx = 0; tx < w; ++tx) {
			if (!IsGreatRiver(recs[static_cast<size_t>(ty) * w + tx])) continue;
			float cw[2];
			c5r::arc::plotToWorldXY(g, static_cast<int32_t>(tx), static_cast<int32_t>(ty), cw);
			const float tcx = cw[0], tcy = cw[1];
			const float R = 38.0f;
			const int tc0 = (std::max)(0, static_cast<int>(std::floor((tcx - R + g.ox) / g.sx)));
			const int tc1 = (std::min)(static_cast<int>(g.samplesX) - 1, static_cast<int>(std::ceil((tcx + R + g.ox) / g.sx)));
			const int tr0 = (std::max)(0, static_cast<int>(std::floor((tcy - R + g.oy) / g.sy)));
			const int tr1 = (std::min)(static_cast<int>(g.samplesY) - 1, static_cast<int>(std::ceil((tcy + R + g.oy) / g.sy)));
			// 1. normal ground statistics from the tile's land samples. The old thin-river valley
			// (lower floor + flood-plain paint) can cover most of a tile, so its own material/height
			// must not become the yardstick: normal ground is the highest common plateau of the tile
			// (the valley floor sits below it), and its material is the mode among samples at that height.
			uint32_t matHist[256] = {};
			uint16_t hHist[256] = {};   // high-byte histogram
			uint32_t farN = 0;
			for (int r = tr0; r <= tr1; ++r) {
				const float py = r * g.sy - g.oy;
				for (int c = tc0; c <= tc1; ++c) {
					const float px = c * g.sx - g.ox;
					const float ddx = (px - tcx) / 34.0f, ddy = (py - tcy) / 34.0f;
					// rough hex membership around the tile centre
					const float ax = std::fabs(ddx), ay = std::fabs(ddy);
					if (ax > 0.75f || ay > 0.75f || ax + ay * 0.577f > 0.85f) continue;
					const size_t idx = static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c);
					const uint16_t hv = g.h[idx];
					// skip sea/lake beds (their drawn height sits below the water plane;
					// inland ground including the old river valley is byte ~55-59)
					if ((hv >> 8) * g.sz < g.waterZ + 0.3f) continue;
					++hHist[hv >> 8];
					if (haveMat) ++matHist[g.mat[idx]];
					++farN;
				}
			}
			if (farN < 80) continue;
			// Ignore isolated high samples from a neighbouring hill.
			int maxByte = 255;
			uint32_t upperCount = 0;
			while (maxByte > 0 && (upperCount += hHist[maxByte]) < farN / 10) --maxByte;
			uint16_t normalByte = 0; uint32_t bestH = 0;
			for (int k = (std::max)(0, maxByte - 1); k <= maxByte; ++k)
				if (hHist[k] > bestH) { bestH = hHist[k]; normalByte = static_cast<uint16_t>(k); }
			const uint16_t normalH = static_cast<uint16_t>(normalByte << 8);
			uint32_t matAtNormal[256] = {};
			uint32_t matAtNormalN = 0;
			if (haveMat) {
				for (int r = tr0; r <= tr1; ++r) {
					const float py = r * g.sy - g.oy;
					for (int c = tc0; c <= tc1; ++c) {
						const float px = c * g.sx - g.ox;
						const float ddx = (px - tcx) / 34.0f, ddy = (py - tcy) / 34.0f;
						const float ax = std::fabs(ddx), ay = std::fabs(ddy);
						if (ax > 0.75f || ay > 0.75f || ax + ay * 0.577f > 0.85f) continue;
						const size_t idx = static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c);
						if ((g.h[idx] >> 8) != normalByte) continue;
						++matAtNormal[g.mat[idx]];
						++matAtNormalN;
					}
				}
			}
			uint8_t normalMat = 0; uint32_t bestM = 0;
			if (matAtNormalN > 0) {
				for (int k = 0; k < 256; ++k) if (matAtNormal[k] > bestM) { bestM = matAtNormal[k]; normalMat = static_cast<uint8_t>(k); }
			} else {
				for (int k = 0; k < 256; ++k) if (matHist[k] > bestM) { bestM = matHist[k]; normalMat = static_cast<uint8_t>(k); }
			}
			// 2. restore the old valley away from our own bank slope
			for (int r = tr0; r <= tr1; ++r) {
				const float py = r * g.sy - g.oy;
				for (int c = tc0; c <= tc1; ++c) {
					const float px = c * g.sx - g.ox;
					const float ddx = (px - tcx) / 34.0f, ddy = (py - tcy) / 34.0f;
					const float ax = std::fabs(ddx), ay = std::fabs(ddy);
					if (ax > 0.75f || ay > 0.75f || ax + ay * 0.577f > 0.85f) continue;
					const float d = distToRiver(px, py);
					if (d > kTroughFillBand + 12.0f) continue;
					const size_t idx = static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c);
					uint16_t& hv = g.h[idx];
					if ((hv >> 8) * g.sz < g.waterZ + 0.3f || (hv >> 8) >= normalByte) continue;
					bool ch = false;
					// The old thin river painted this tile's valley (flood plain material). Restore the
					// ground material everywhere in the tile, including beside/under our own ribbon: the
					// carve below then shapes the native channel, so the green paint must not survive.
					if (haveMat && g.mat[idx] != normalMat) { g.mat[idx] = normalMat; ch = true; }
					// Raise the dry old valley floor; sea/lake beds and the submerged trough are left to the
					// carve loop below (which floors them to the bed floor).
					if (hv < normalH) { hv = normalH; ch = true; }
					if (ch) changed = true;
				}
			}
		}
	}
	for (int r = r0; r <= r1; ++r) {
		const float py = r * g.sy - g.oy;
		for (int c = c0; c <= c1; ++c) {
			uint16_t& hv = g.h[static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c)];
			const float px = c * g.sx - g.ox;
			if (cells.empty()) continue;
			const bool inTile = InGreatTile(cells, px, py);
			const bool receiver = !inTile && InGreatTile(wetCells, px, py);
			if (!inTile && !receiver && !inOrNearGreatTile(px, py, kCarveOuterRadius)) continue;
			float dmin2 = 1e30f;
			size_t bestSeg = 0;
			float bestT = 0.0f;
			for (size_t si = 0; si < segs.size(); ++si) {
				const P2& a = segs[si].a.centre;
				const P2& b = segs[si].b.centre;
				const float dx = b.x - a.x, dy = b.y - a.y;
				const float dd = dx * dx + dy * dy;
				float t = dd > 1e-9f ? ((px - a.x) * dx + (py - a.y) * dy) / dd : 0.0f;
				t = std::min(1.0f, std::max(0.0f, t));
				const float ex = a.x + t * dx - px, ey = a.y + t * dy - py;
				const float d2 = ex * ex + ey * ey;
				if (d2 < dmin2) { dmin2 = d2; bestSeg = si; bestT = t; }
			}
			if (dmin2 > kTroughFillBand * kTroughFillBand) continue;
			const float d = std::sqrt(dmin2);
			const float origZ = hv * g.sz / 255.0f;
			const Seg& bs = segs[bestSeg];
			// Never backfill the receiving lake or sea as an obsolete trough.
			if (bs.mouth && (hv >> 8) * g.sz <= g.waterZ) continue;
			const float waterZ = bs.a.surfaceZ + (bs.b.surfaceZ - bs.a.surfaceZ) * bestT;
			// The drawn terrain height is the sample's high byte at g.sz per step,
			// so floor the bed in high-byte units and keep that drawn floor below
			// the river surface here. Inland the floor sits kCarveFloorLift above
			// the water plane (the sea surface with its waves stays below it);
			// near the mouth the surface tapers to the sea and the floor follows
			// so the water still has a bed to sit in.
			const float floorWorld =
			    (std::min)(g.waterZ + kCarveFloorLift, waterZ - kCarveUnderSurface - 0.04f);
			uint16_t floorByte = static_cast<uint16_t>(
			    (std::min)(65535.0, static_cast<double>(std::ceil(floorWorld / g.sz))));
			// Rendering uses the high byte, while heightAtSample reads the packed
			// value divided by 255. Leave room for both and for station rounding.
			if (floorByte > 0 && floorByte * (256.0f / 255.0f) * g.sz > waterZ - kCarveUnderSurface) --floorByte;
			const uint16_t floorU16 = static_cast<uint16_t>(floorByte << 8);
			if (hv < floorU16) {
				// The EXE carved the old thin-river channel (and its wide dead-end
				// flare) below the sea plane; with the thin river replaced by the Great
				// River, the global sea plane showed through it as green patches inside
				// the Great River plots. Fill that old trough up to the bed floor so the
				// sea plane no longer shows; the live thin rivers outside are untouched.
				if (inTile && d <= kTroughFillBand) { hv = floorU16; changed = true; }
				continue;   // water / shoreline: never carve below the floor
			}
			const float weight = bs.mouth && (inTile || receiver) ? 1.0f : CoastCarveWeight(hv, g);
			if (weight <= 0.0f) continue;
			// Match the ribbon's linear interpolation between section widths,
			// including the independent left/right bank factors. Use the side
			// of the nearest section the sample lies on.
			const float adx = bs.b.centre.x - bs.a.centre.x, ady = bs.b.centre.y - bs.a.centre.y;
			const float alen = std::sqrt(adx * adx + ady * ady);
			const float anx = alen > 1e-6f ? -ady / alen : 0.0f, any = alen > 1e-6f ? adx / alen : 1.0f;
			const float lat = (px - (bs.a.centre.x + adx * bestT)) * anx +
			                  (py - (bs.a.centre.y + ady * bestT)) * any;
			const float factor = lat >= 0.0f
			    ? bs.a.leftFactor + (bs.b.leftFactor - bs.a.leftFactor) * bestT
			    : bs.a.rightFactor + (bs.b.rightFactor - bs.a.rightFactor) * bestT;
			const float sc = (bs.a.scale + (bs.b.scale - bs.a.scale) * bestT) * factor;
			if (d >= kCarveOuterRadius * sc) continue;
			// Outside the Great River plots only the outer bank slope is allowed
			// (never the bed or the waterline), so a foreign tile is never sunk
			// under water but the bank slope continues smoothly across the edge.
			if (!inTile && !(receiver && bs.mouth) && d <= kRibbonHalfWidth * sc) continue;
			const float inside = (lat >= 0 ? 1.0f : -1.0f) * (bs.a.bend + (bs.b.bend - bs.a.bend) * bestT);
			const float destZ = BankCarveZ(d, sc, waterZ, origZ, floorByte * g.sz, inside);
			if (destZ >= origZ) continue;
			const float z = origZ + (destZ - origZ) * weight;
			const long nh = static_cast<long>(z * 255.0f / g.sz + 0.5f);
			uint16_t nv = static_cast<uint16_t>(nh < 0 ? 0 : (nh > 65535 ? 65535 : nh));
			if (nv < floorU16) nv = floorU16;
			if (nv != hv) { hv = nv; changed = true; }
		}
	}
	return changed;
}

}} // namespace srvrender::greatriver
