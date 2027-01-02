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
#include <unordered_map>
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
	bool joinsStem = false;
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
	std::vector<std::array<P2,2>> forkBanks;
    // Retain the selected arms, not every pair of adjacent feature tiles.
    struct Outlet { size_t plot; float dx,dy; bool water; };
    std::vector<Outlet> outlets;
};

static const char* const kFeatureType = "FEATURE_SP_GREAT_RIVER";
static const float kRibbonWidth = 16.0f;
static const float kRibbonHalfWidth = 8.0f;
static const float kCarveOuterRadius = 32.0f;
// Conservative carve coverage: a water triangle can be thinner than one height
// sample (tight bends, seam slivers). Accept samples within this many world
// units of the strip triangle so the ground under the visible water is carved.
static const float kCarveDilate = 1.0f;
// Stage 2B bank profile: outer slope reach scales with each bank's half-width
// so the bank stays proportional to the river instead of being a fixed-width
// valley. A small minimum keeps narrow tapered ends from getting a cliff.
// Positive bend means the left bank is inside the bend; inside bends get a
// wider, gentler slope, outside bends a narrower, steeper one.
static const float kBankReachMin = 2.0f;
static const float kBankReachScale = 1.0f;
static const float kBankBendSlope = 0.35f;
// Stage 2B bed profile: the outer bend is scoured deeper, the inside bend is
// shallower. The modifier is applied to the centre bump only, so the waterline
// and the bank edge stay untouched.
static const float kBedBendAsym = 0.45f;
// Stage 2C navigable river width: widen the interior of each main stem to a
// navigable band. The target is a multiple of the stock nominal width, clamped
// to [18, 28] world units (a 64-unit tile is 28%-44% wide). Stock joins, mouth
// flares and end tapers keep their original width; the change blends over
// kNavEndBlend units.
static const float kNavWidthScale = 1.45f;
static const float kNavMinWidth = 19.0f;
static const float kNavMaxWidth = 28.0f;
static const float kNavEndBlend = 20.0f;
static const float kNavStockKeep = 24.0f;
static const float kNavMouthKeep = 34.0f;
static const float kNavTaperKeep = 16.0f;
// A 20-28 unit river needs a bend radius larger than its half-width. Smooth
// the centreline with a Gaussian low-pass over arc length before applying the
// width, so the inner bank does not fold at the old 11-13 unit bends. The
// Gaussian is blended back to the original line at the chain ends so stock
// docks, mouth flares and tapers keep their authored positions.
static const float kNavBendSmoothSigma = 12.0f;
static const float kNavBendBlendFront = 30.0f;
static const float kNavBendBlendBack = 40.0f;
// Stage 2B terrain profile: TerrainTypes 0=grass, 1=plains, 2=desert.
// Grass holds a wider, gentler bank; desert is steeper. The factor multiplies
// the outer-slope reach (a longer reach produces a gentler slope).
inline float TerrainBankFactor(int terrain)
{
	switch (terrain) {
	case 0: return 1.15f;
	case 2: return 0.82f;
	default: return 1.0f;
	}
}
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
static const float kWaterLift = 1.15f;          // river surface minimum above the water plane (inland)
static const float kCarveFloorLift = 0.20f;     // carved terrain minimum above the water plane (high-byte safe; drawn bed >= waterZ+0.28)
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

inline bool RillEligible(const SrvFeed::PlotRecord& r)
{
	// No real rivers, wonders, cities, roads or improvements.
	return r.known && r.plotType==2 && r.terrain>=0 && r.terrain<=2 &&
	       !(r.flags & (1|8|16)) && !r.riverEdges && r.route<0 && r.improvement<0;
}

inline uint32_t GreatRiverMaskHash(const SrvFeed::PlotRecord* recs, size_t n, uint32_t width, bool wrap)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < n; ++i)
		if (IsGreatRiver(recs[i])) {
			h ^= static_cast<uint32_t>(i);
			h *= 16777619u;
			// Local stock edges, bank material and receiving water can all
			// change while the set of Great River features stays identical.
			if (!width) continue;
			for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
				int x=int(i%width)+dx, y=int(i/width)+dy;
				if (wrap) x=(x+int(width))%int(width);
				if (x<0 || x>=int(width) || y<0 || size_t(y)*width+x>=n) continue;
				const auto& r=recs[size_t(y)*width+x];
				h ^= uint32_t(uint8_t(r.terrain)) | (uint32_t(uint8_t(r.plotType))<<8) |
				     (uint32_t(r.riverEdges)<<16) | (uint32_t(r.known & 4)<<24);
				h *= 16777619u;
			}
		}
	return h;
}

// Rills are decals on the solved river, not part of its water mesh. Keep
// their eligibility in a separate key so an improvement appearing or
// disappearing can refresh the bank decals without rebuilding or re-carving
// the Great River.
inline uint32_t GreatRiverRillMaskHash(const SrvFeed::PlotRecord* recs, size_t n)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < n; ++i)
		if (IsGreatRiver(recs[i]) && RillEligible(recs[i])) {
			h ^= static_cast<uint32_t>(i);
			h *= 16777619u;
		}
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

// Check between stations too: two wet vertices may straddle a narrow beach.
inline bool SubmergedMouth(const c5r::heightfield::HeightGrid& g, const RiverPath& path, bool back)
{
	const size_t n=path.pts.size();
	float remaining=kWaterEndFade;
	for(size_t j=1;j<n;++j) {
		const size_t a=back?n-j:j-1, b=back?n-j-1:j;
		const P2 p=path.pts[a];
		float dx=path.pts[b].x-p.x, dy=path.pts[b].y-p.y;
		const float period=g.samplesX*g.sx;
		if(g.wrapX && period>0) dx-=period*std::round(dx/period);
		const float length=std::hypot(dx,dy);
		if(length<1e-5f) continue;
		const float span=(std::min)(remaining,length);
		const int steps=int(std::ceil(span/(.5f*(std::min)(g.sx,g.sy))));
		for(int k=0;k<=steps;++k) {
			const float t=span*k/(steps*length);
			const float half=.5f*kRibbonHalfWidth*(path.scale[a]+t*(path.scale[b]-path.scale[a]));
			for(int lane=-1;lane<=1;++lane)
				if(RiverTerrainZ(g,{p.x+t*dx-lane*half*dy/length,p.y+t*dy+lane*half*dx/length})>=g.waterZ)
					return false;
		}
		remaining-=span;
		if(remaining<=0) return true;
	}
	return false;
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
	float pool = 0.f; // blend after the final water mesh is mapped back to sections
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
		const size_t root=rp.forkBanks.empty()?0:rp.forkBanks.size()-1;
		const float endDist = (std::min)(cum[i]-cum[root], cum.back() - cum[i]);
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
		if (i<rp.forkBanks.size()) {
			auto& section=sections.back();
			const auto& lr=rp.forkBanks[i];
			const float width=2*section.ribbonHalf();
			section.normal={(lr[0].x-lr[1].x)/width,(lr[0].y-lr[1].y)/width};
		}
	}
	return sections;
}

// Stock carvers operate on packed 16-bit heights. The caller may impose
// a higher inland floor to keep the global sea plane below the bed.
inline float ProfileHeight(float old,float target,float w)
{
	return old+(target-old)*(std::min)(1.f,(std::max)(0.f,w));
}
inline float LowerBed(float old,float target,float weight,float centre,float safe,
                      float bend=0.f,float across=0.f)
{
	const float w2=(std::max)(0.f,(std::min)(1.f,3*centre));
	// across*bend < 0 on the outer bend, > 0 on the inside bend.
	const float asym=(std::max)(0.35f,(std::min)(1.8f,1.f-kBedBendAsym*across*bend));
	const float bump=std::sin(w2*1.57075f)*(65535.f/60.f)*asym;
	const float floor=(std::max)(65535.f*0.17533989f,safe);
	return (std::min)(old,(std::max)(floor,ProfileHeight(old,target-bump,weight)));
}

// World heights. Let the estuary bed cross the sea plane only inside
// the mouth. Preserve the outer banks and any deeper seabed.
inline float EstuaryBed(float bed,float surface,float sea,float across)
{
    const float channel=BankSmooth((.88f-std::fabs(across))/.56f);
    const float tide=BankSmooth((kWaterLift-(surface-sea))/(kWaterLift-kMouthEndLift));
    return bed+channel*tide*((std::min)(bed,surface-.95f)-bed);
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
    const RiverPath& main, const std::vector<BankSection>& sections, const std::vector<RiverPath>& paths,
    bool includeFitted=true)
{
	std::vector<std::array<float, 2>> weights(sections.size(), {0.0f, 0.0f});
	if (sections.empty()) return weights;
	for (const RiverPath& branch : paths) {
		// only the short thin-river connectors (priority 2) blend the main bank;
		// the unified thin-river chains (priority 3) are separate ribbons
		if (&branch == &main || (branch.waterPriority != 2 && !branch.joinsStem) || branch.pts.size() < 2) continue;
		if (!includeFitted && branch.waterPriority==2 && !branch.forkBanks.empty()) continue;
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
		if (best>(branch.joinsStem?4*4:24*24)) continue;
		const size_t prev = branch.pts.size() - 2;
		const P2 approach=branch.joinsStem?branch.pts[prev>10?prev-10:0]:
		    branch.forkBanks.empty()?branch.pts[prev]:branch.pts[prev/2];
		const float dx = approach.x - root.x, dy = approach.y - root.y;
		const int side = dx * sections[nearest].normal.x + dy * sections[nearest].normal.y >= 0.0f ? 0 : 1;
		for (size_t i = 0; i < sections.size(); ++i) {
			const float distance = std::fabs(sections[i].along - sections[nearest].along);
			const float weight = branch.joinsStem?1.0f-BankSmooth((distance-4.f)/12.f):
			    branch.forkBanks.empty()?1.0f-BankSmooth(distance/8.0f):
			    1.0f-BankSmooth((distance-4.0f)/9.0f);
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

inline const GreatHex* ContainingGreatTile(const std::vector<GreatHex>& cells, float px, float py) {
	for (const GreatHex& cell : cells) {
		if (px < cell.minx || px > cell.maxx || py < cell.miny || py > cell.maxy) continue;
		bool inside = true;
		for (int e = 0; e < 6; ++e) {
			const P2& a = cell.c[e];
			const P2& b = cell.c[(e + 1) % 6];
			if ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x) < -0.01f) { inside = false; break; }
		}
		if (inside) return &cell;
	}
	return nullptr;
}

inline bool InGreatTile(const std::vector<GreatHex>& cells,float px,float py) {
	return ContainingGreatTile(cells,px,py)!=nullptr;
}

// Join two adjacent stock inlets to opposite sides of one trunk section.
// The last inlet edge is also the lateral edge of the trunk's final quad.
inline bool BuildSourceFork(RiverPath& main, RiverPath& arm)
{
	auto len=[](P2 v){return std::hypot(v.x,v.y);};
	auto sub=[](P2 a,P2 b){return P2{a.x-b.x,a.y-b.y};};
	auto add=[](P2 a,P2 b,float s){return P2{a.x+s*b.x,a.y+s*b.y};};
	auto dot=[](P2 a,P2 b){return a.x*b.x+a.y*b.y;};
	const P2 a=main.pts.front(), b=arm.pts.front();
	if (len(sub(a,b))>82 || len(sub(arm.pts.back(),a))>65) return false;
	for (size_t k=12;k+4<main.pts.size();++k) {
		const P2 p=main.pts[k];
		float d=len(sub(p,a));
		if (d<50) continue;
		if (d>76) break;
		P2 f=sub(main.pts[k+4],p);
		if (len(f)<0.01f) continue;
		f=add({},f,1/len(f));
		P2 n{-f.y,f.x};
		if (dot(sub(p,a),f)<30 || dot(sub(p,b),f)<30) continue;
		float side=dot(sub(b,a),n)>0?1.f:-1.f;
		if (side*dot(sub(b,a),n)<14) continue;
		const float half=kRibbonHalfWidth*main.scale[k];
		const P2 inner=add(p,f,-5), outer=add(p,n,side*half);
		auto shape=[&](RiverPath& path,size_t end,P2 l,P2 r) {
			P2 start=path.pts.front(), dir=sub(path.pts[1],start);
			if (len(dir)<0.001f) return false;
			dir=add({},dir,1/len(dir));
			P2 normal{-dir.y,dir.x};
			float reach=len(sub(p,start));
			if (dot(dir,sub(p,start))<0.2f*reach) return false;
			path.forkBanks.resize(end+1);
			const float z0=path.zOverride[0], z1=main.zOverride[k];
			for (size_t i=0;i<=end;++i) {
				float t=float(i)/end,u=1-t;
				auto curve=[&](P2 target,float s) {
					P2 origin=add(start,normal,s*kRibbonHalfWidth*path.scale[0]);
					P2 c=add(origin,dir,reach*0.31f);
					P2 e=add(target,f,-reach*0.26f);
					// Keep the outer bank wide through the turn. Only the two
					// inner banks pull apart to leave a tapered tongue of land.
					e=add(e,n,s*(len(sub(target,inner))<0.1f?-3.4f:0.8f));
					return add(add(add(add({},origin,u*u*u),c,3*u*u*t),e,3*u*t*t),target,t*t*t);
				};
				P2 x=curve(l,1),y=curve(r,-1);
				// A rotating section loses projected width when its banks
				// interpolate independently. Restore the width normal to
				// the local flow, fading to the exact shared end section.
				if (i && i<end) {
					const P2 mid=add(x,sub(y,x),0.5f);
					const P2 flow=sub(mid,path.pts[i-1]);
					const float speed=len(flow);
					if (speed<1e-5f) return false;
					const P2 axis{-flow.y/speed,flow.x/speed};
					const float desired=3.4f+0.7f*BankSmooth(t);
					const float widen=(std::max)(0.f,desired-dot(sub(x,mid),axis))
					    *BankSmooth(t*4)*BankSmooth((1-t)*3);
					x=add(x,axis,widen); y=add(y,axis,-widen);
				}
				path.forkBanks[i]={x,y};
				if (i) {
					auto prev=path.forkBanks[i-1];
					auto cross=[](P2 x,P2 y){return x.x*y.y-x.y*y.x;};
					if (cross(sub(prev[1],prev[0]),sub(y,prev[0]))<=0 ||
					    cross(sub(y,prev[0]),sub(x,prev[0]))<=0) return false;
				}
				path.pts[i]=add(x,sub(y,x),0.5f);
				path.scale[i]=len(sub(x,y))/(2*kRibbonHalfWidth);
				path.zOverride[i]=z0+(z1-z0)*BankSmooth(t);
				path.uvAlong[i]=kStockJoinU+(main.uvAlong[k]-kStockJoinU)*BankSmooth(t);
			}
			return true;
		};
		RiverPath trunk=main, inlet=arm;
		P2 bankEnd=add(inner,n,-side*half);
		if (!shape(trunk,k-1,side>0?inner:bankEnd,side>0?bankEnd:inner) ||
		    !shape(inlet,inlet.pts.size()-1,side>0?outer:inner,side>0?inner:outer)) continue;
		// Replace the two converging inner margins with complementary
		// halves of a quadratic fillet. Both paths use the same midpoint.
		const size_t ti=side>0?0:1, ai=1-ti;
		auto shoulder=[&](const RiverPath& path,size_t edge) {
			size_t i=path.forkBanks.size()-1;
			while (i && len(sub(path.forkBanks[i][edge],inner))<11) --i;
			return i;
		};
		const size_t l=shoulder(trunk,ti), r=shoulder(inlet,ai);
		const P2 x=trunk.forkBanks[l][ti], y=inlet.forkBanks[r][ai];
		auto fillet=[&](RiverPath& path,size_t edge,size_t begin,bool back) {
			const size_t end=path.forkBanks.size()-1;
			for (size_t i=begin+1;i<=end;++i) {
				float t=0.5f*float(i-begin)/(end-begin);
				if (back) t=1-t;
				auto& lr=path.forkBanks[i];
				lr[edge]=add(add(add({},x,(1-t)*(1-t)),inner,2*t*(1-t)),y,t*t);
				const auto& prev=path.forkBanks[i-1];
				auto cross=[](P2 a,P2 b){return a.x*b.y-a.y*b.x;};
				if (cross(sub(prev[1],prev[0]),sub(lr[1],prev[0]))<=0 ||
				    cross(sub(lr[1],prev[0]),sub(lr[0],prev[0]))<=0) return false;
				path.pts[i]=add(lr[0],sub(lr[1],lr[0]),0.5f);
				path.scale[i]=len(sub(lr[0],lr[1]))/(2*kRibbonHalfWidth);
			}
			return true;
		};
		RiverPath rounded=trunk, curved=inlet;
		if (fillet(rounded,ti,l,false) && fillet(curved,ai,r,true)) {
			trunk=std::move(rounded);
			inlet=std::move(curved);
		}
		// The last half-width section opens onto the full trunk. Sample
		// both banks over that gap at normal ribbon spacing. The inlet
		// triangulator consumes the entire resulting bank interval.
		const auto from=trunk.forkBanks.back();
		const std::array<P2,2> to={add(p,n,half),add(p,n,-half)};
		const float span=(std::max)(len(sub(to[0],from[0])),len(sub(to[1],from[1])));
		const size_t rows=(std::max)(size_t(2),size_t(std::ceil(span/1.75f)));
		// Stay within the inlet triangulator's 40-quad rim search.
		if (rows>40 || inlet.pts.size()<13) continue;
		for (size_t j=1;j<rows;++j) {
			const float t=float(j)/rows;
			const P2 left=add(from[0],sub(to[0],from[0]),t);
			const P2 right=add(from[1],sub(to[1],from[1]),t);
			trunk.forkBanks.push_back({left,right});
			const size_t at=k+j-1;
			trunk.pts.insert(trunk.pts.begin()+at,add(left,sub(right,left),0.5f));
			trunk.scale.insert(trunk.scale.begin()+at,len(sub(left,right))/(2*kRibbonHalfWidth));
			trunk.zOverride.insert(trunk.zOverride.begin()+at,main.zOverride[k]);
			trunk.uvAlong.insert(trunk.uvAlong.begin()+at,main.uvAlong[k]);
		}
		trunk.forkBanks.push_back(to);
		main=std::move(trunk);
		arm=std::move(inlet);
		return true;
	}
	return false;
}

// End a side inlet at the bank, with both margins turning along the shore.
inline bool RoundInlet(RiverPath& arm,const std::vector<BankSection>& trunk,const c5r::heightfield::HeightGrid& g)
{
	if (trunk.size()<10 || arm.pts.size()<10 || !arm.forkBanks.empty()) return false;
	auto delta=[](P2 a,P2 b){return P2{a.x-b.x,a.y-b.y};};
	auto move=[](P2 p,P2 v,float s){return P2{p.x+s*v.x,p.y+s*v.y};};
	auto len=[](P2 p){return std::hypot(p.x,p.y);};
	auto cross=[](P2 x,P2 y){return x.x*y.y-x.y*y.x;};
	P2 start=arm.pts.front(), dir=delta(arm.pts[1],start);
	if (len(dir)<0.001f) return false;
	dir=move({},dir,1/len(dir));
	float best=1e9f;
	size_t root=0;
	for (size_t i=0;i<trunk.size();++i) {
		float d=len(delta(start,trunk[i].centre));
		if (d<best) {best=d;root=i;}
	}
	const P2 offset=delta(start,trunk[root].centre), n=trunk[root].normal;
	const int side=offset.x*n.x+offset.y*n.y>0?1:-1;
	auto bank=[&](size_t i) {
		const auto& s=trunk[i];
		return move(s.centre,s.normal,side>0?s.leftHalf():-s.rightHalf());
	};
	// Bias toward downstream without letting the connector run along the channel.
	while (root+1<trunk.size() && len(delta(bank(root),arm.pts.back()))>12 &&
	       len(delta(bank(root+1),arm.pts.back()))<len(delta(bank(root),arm.pts.back()))) ++root;
	// Keep the opening proportional to the feeding channel. The
	// connector widens on approach but cannot fan out across a full bend.
	const float nominalLip=(std::max)(6.f,(std::min)(8.f,2.5f*kRibbonHalfWidth*arm.scale.front()));
	// Near a tight bend or a mouth, retry with a smaller opening and shorter
	// control handles before keeping the overlapping centreline fallback.
	auto tryOpening=[&](float lip,float approach,float turn,float minReach) {
		size_t lo=root,hi=root;
		while (lo && trunk[root].along-trunk[lo].along<lip) --lo;
		while (hi+1<trunk.size() && trunk[hi].along-trunk[root].along<lip) ++hi;
		if (!lo || hi+1>=trunk.size() || hi-lo>40) return false;
		size_t ends[2]={side>0?hi:lo,side>0?lo:hi};
		const float reach=len(delta(bank(root),start));
		if (reach<minReach || reach>85) return false;
		RiverPath tmp=arm;
		tmp.forkBanks.resize(tmp.pts.size());
		for (size_t i=0;i<tmp.pts.size();++i) {
			const float t=float(i)/(tmp.pts.size()-1),u=1-t;
			auto& pair=tmp.forkBanks[i];
			for (int j=0;j<2;++j) {
				const size_t k=ends[j];
				P2 a=move(start,{-dir.y,dir.x},(j?-1:1)*kRibbonHalfWidth*arm.scale.front());
				P2 b=move(a,dir,reach*approach);
				P2 d=bank(k), tangent=delta(bank(k==lo?k+1:k-1),d);
				if (len(tangent)<0.001f) return false;
				P2 c=move(d,tangent,turn*lip/len(tangent));
				pair[j]=move(move(move(move({},a,u*u*u),b,3*t*u*u),c,3*t*t*u),d,t*t*t);
			}
			if (i) {
				const auto& prev=tmp.forkBanks[i-1];
				if (cross(delta(prev[1],prev[0]),delta(pair[1],prev[0]))<=0 ||
				    cross(delta(pair[1],prev[0]),delta(pair[0],prev[0]))<=0) return false;
			}
			tmp.pts[i]=move(pair[0],delta(pair[1],pair[0]),0.5f);
			tmp.scale[i]=len(delta(pair[0],pair[1]))/(2*kRibbonHalfWidth);
			tmp.zOverride[i]=arm.zOverride.front()+(trunk[root].surfaceZ-arm.zOverride.front())*BankSmooth(t);
		}
		arm=std::move(tmp);
		return true;
	};
	// A longer tangent spreads the corner over several stations instead of
	// finishing nearly the whole turn in the final few sub-sample edges.
	if (tryOpening(nominalLip,0.41f,1.25f,25.f)) return true;
	if (tryOpening(nominalLip,0.41f,0.88f,25.f)) return true;
	for (float lipScale : {0.8f,0.6f,0.45f})
		for (float approach : {0.32f,0.22f,0.12f})
			if (tryOpening(nominalLip*lipScale,approach,0.45f,12.f)) return true;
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
		// Only (tile,skip) is excluded. The opposite edge (A,B)
		// necessarily shares one bank with it and can carry the upstream.
		if (dAB >= 0 && edgeRiver(A, dAB)) return true;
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
			if (r.plotType == 3) {
				const bool large = waterAtLeast(j, 8);
				if (!large && (dot < 0.45f || hasStockDock(leaf))) continue;
				const float score = dot + (large ? 3.0f : 0.0f);
				if (!haveWater || score > bestWaterDot) {
					haveWater = true; bestWaterDot = score;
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
		std::vector<BankSection> mainSections;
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
			if (mainSections.empty()) mainSections=BuildBankSections(main,g);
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
			const P2 C2{S.x - tx * chord * 0.32f, S.y - ty * chord * 0.32f};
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
			// The stock thin river's level at the dock is the connector's upstream
			// end. Ramp monotonically down to the main stem instead of following the
			// terrain under the connector: the terrain-following profile bulged above
			// both ends (a water tongue) and left a dry wedge between the channels.
			// The carve below lowers the ground under the connector to this profile.
			const float zStart = (std::max)(RiverTerrainZ(g, start), g.waterZ + 0.06f) + 0.08f;
			// ~1.6 world units per station on the connector (stock density).
			const int steps = 44;
			for (int s = 0; s <= steps; ++s) {
				const float t = static_cast<float>(s) / steps;
				const float u = 1.0f - t;
				const float w0 = u * u * u, w1 = 3.0f * u * u * t, w2 = 3.0f * u * t * t, w3 = t * t * t;
				br.pts.push_back({w0 * start.x + w1 * C1.x + w2 * C2.x + w3 * S.x,
				                  w0 * start.y + w1 * C1.y + w2 * C2.y + w3 * S.y});
				const float ease = t * t * (3.0f - 2.0f * t);
				const float neckScale = kStockJoinScale * (0.60f + 0.40f * BankSmooth(t / 0.35f));
				br.scale.push_back(neckScale + (s0 - neckScale) * ease);
				br.zOverride.push_back(zStart + (zS - zStart) * BankSmooth(t));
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
	                         const P2* join, float joinZ, std::vector<RiverPath>& out) {
		if (order.empty()) return;
		std::vector<P2> pts;
		std::vector<float> pscale;
		for (size_t i = 0; i < order.size(); ++i) {
			pts.push_back(i + 1 == order.size() && join ? *join : centre[order[i]]);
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
				// Ordered downstream: overlap -> dock -> tangent -> stem.
				if (haveDir && !aligned) {
					const float handle = (std::min)(tl2 * 0.32f, 14.0f);
					pts.insert(pts.begin(), P2{e.x + downDir.x * handle, e.y + downDir.y * handle});
					pscale.insert(pscale.begin(), kStockJoinScale);
				}
				pts.insert(pts.begin(), e);
				pscale.insert(pscale.begin(), kStockJoinScale);
				if (haveDir && overlap > 0.5f) {
					pts.insert(pts.begin(), P2{e.x - downDir.x * overlap, e.y - downDir.y * overlap});
					pscale.insert(pscale.begin(), 0.42f);
				}
			}
		}
		if (order.size() == 1) {
			// Connect across a one-plot isthmus only where the two water
			// neighbours are opposite and separated by land on both sides.
			size_t water[6];
			for (int d=0;d<6;++d) {
				size_t j;
				water[d]=plotNeighbour(order[0],d,j) && recs[j].plotType==3?j:n;
			}
			for (int d=0;d<3;++d) {
				if (water[d]==n || water[d+3]==n || water[(d+1)%6]!=n || water[(d+5)%6]!=n ||
				    water[(d+2)%6]!=n || water[(d+4)%6]!=n) continue;
				frontReceiver=water[d+3]; backReceiver=water[d];
				frontWet=backWet=extendFront=extendBack=true;
				pts={waterMouth(order[0],frontReceiver),centre[order[0]],waterMouth(order[0],backReceiver)};
				pscale={1.f,0.85f,1.f};
				break;
			}
			for (int d = 0; !backWet && d < 6; ++d) {
				size_t j;
				if (!plotNeighbour(order[0], d, j) || recs[j].plotType != 3) continue;
				backReceiver = j;
				backWet = extendBack = true;
				pts.push_back(waterMouth(order[0], j));
				pscale.push_back(1.0f);
				break;
			}
		} else if (extendBack) {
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
			// A retained border can end behind the last plot centre. Going
			// through that centre first doubles back along the same river.
			const P2 prev=centre[order[order.size()-2]];
			if (backStock && dx*wrapDelta(prev.x-leaf.x)+dy*(prev.y-leaf.y)>0 && pts.size()>1) {
				pts.back()=e;
				pscale.back()=kStockJoinScale;
			} else if (!waterEnd && l > kUpstreamTaperStop + 4.0f) {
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
		if (pts.size() == 1) {
			// A solitary inland feature has no inferred flow direction.
			const P2 c = pts.front();
			pts = {{c.x - 21, c.y - 4}, c, {c.x + 21, c.y + 4}};
			pscale = {0.05f, 0.85f, 0.05f};
		}
		if (!extendFront) pscale.front() = 0.06f;
		if (!extendBack && !join) pscale.back() = 0.06f;
		if (pts.size() == 2 && !extendFront) {
			pts.insert(pts.begin()+1, P2{pts[0].x + wrapDelta(pts[1].x-pts[0].x)*0.5f, (pts[0].y+pts[1].y)*0.5f});
			pscale.insert(pscale.begin()+1, 0.85f);
		}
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
		// If the retained border points away from the channel, the short
		// tangent handle creates a hairpin. Spread the turn over a hex.
		if (frontStock && mainPath.pts.size()>3 && UnifiedRiversEnabled()) {
			auto& q=mainPath.pts;
			const P2 start=q.front();
			const float dx=q[1].x-start.x, dy=q[1].y-start.y;
			const float dl=std::hypot(dx,dy);
			size_t end=0;
			float run=0;
			bool hairpin=false;
			while (end+2<q.size() && run<84.f) {
				++end;
				const float vx=q[end].x-q[end-1].x,vy=q[end].y-q[end-1].y;
				const float step=std::hypot(vx,vy);
				run+=step;
				if (run>25 && run<50 && dx*vx+dy*vy < 0.66f*dl*step) hairpin=true;
			}
			const P2 finish=q[end];
			const float ex=q[end+1].x-finish.x, ey=q[end+1].y-finish.y, el=std::hypot(ex,ey);
			if (run>=67.f && dl>0.001f && el>0.001f && hairpin) {
				P2 a{start.x+dx*31/dl,start.y+dy*31/dl};
				P2 b{finish.x-ex*19/el,finish.y-ey*19/el};
				// Replace the dense source samples rather than packing
				// hundreds of sliver triangles into the shortened bend.
				auto& scales=mainPath.scale;
				const size_t steps=(std::min)(end,size_t(run/1.55f));
				const float scale0=scales.front(), scale1=scales[end];
				q.erase(q.begin()+steps,q.begin()+end);
				scales.erase(scales.begin()+steps,scales.begin()+end);
				for (size_t i=1;i<steps;++i) {
					float t=float(i)/steps,u=1-t;
					scales[i]=scale0+(scale1-scale0)*BankSmooth(t);
					q[i]={u*u*u*start.x+3*u*u*t*a.x+3*u*t*t*b.x+t*t*t*finish.x,
					      u*u*u*start.y+3*u*u*t*a.y+3*u*t*t*b.y+t*t*t*finish.y};
				}
			}
		}
		// Corner cutting and dock tangents can leave the logical ship position
		// on dry land. Pull a neighbourhood of the sampled spine toward each
		// plot before deriving banks, heights, UVs and branch connections.
		if (UnifiedRiversEnabled() && mainPath.pts.size()>3) {
			auto& q=mainPath.pts;
			std::vector<float> arc(q.size(),0.f);
			for (size_t k=1;k<q.size();++k)
				arc[k]=arc[k-1]+std::hypot(q[k].x-q[k-1].x,q[k].y-q[k-1].y);
			const auto original=q;
			for (size_t tile:order) {
				const P2 c=centre[tile];
				size_t best=0;
				float distance=40.f;
				for (size_t k=0;k<q.size();++k) {
					const float d=std::hypot(wrapDelta(c.x-original[k].x),c.y-original[k].y);
					if (d<distance) { best=k; distance=d; }
				}
				const float slack=2.f*mainPath.scale[best];
				if (distance>=40.f || distance<=slack) continue;
				// Leave the terminal tangent and the shared dock itself fixed.
				// At an opposing dock the correction would drag the first
				// shared rings back upstream. Keep the whole stitch run fixed.
				const float dx0=wrapDelta(c.x-original[best].x),dy0=c.y-original[best].y;
				auto margin=[&](bool stock,size_t end,size_t next) {
					const float dot=dx0*(original[next].x-original[end].x)+dy0*(original[next].y-original[end].y);
					return stock && dot<0.f?kStockJoinOverlap+12.f:8.f;
				};
				const float left=(std::min)(46.f,arc[best]-margin(frontStock,0,1));
				const float right=(std::min)(46.f,arc.back()-arc[best]-margin(backStock,q.size()-1,q.size()-2));
				if (left<30.f || right<30.f) continue;
				const float pull=1.f-slack/distance;
				const float dx=dx0*pull,dy=dy0*pull;
				for (size_t k=0;k<q.size();++k) {
					const float t=(arc[k]-arc[best])/(k<best?left:right);
					if (std::fabs(t)>=1.f) continue;
					const float weight=BankSmooth(1.f-std::fabs(t));
					q[k].x+=weight*dx;
					q[k].y+=weight*dy;
				}
			}
		}
		// Stage 2C bend-radius pass: smooth the centreline with a Gaussian over
		// arc length, then blend back to the original path at the ends. This
		// widens the tight bends (without a kink at a threshold) so the inner
		// bank can carry the navigable width. Ends/docks stay authored.
		if (UnifiedRiversEnabled() && mainPath.pts.size() > 3) {
			auto& q = mainPath.pts;
			const size_t nq = q.size();
			std::vector<float> arc(nq, 0.0f);
			for (size_t k = 1; k < nq; ++k)
				arc[k] = arc[k - 1] + std::hypot(q[k].x - q[k - 1].x, q[k].y - q[k - 1].y);
			const float total = arc.back();
			std::vector<P2> smoothQ(nq);
			const float cutoff = 3.0f * kNavBendSmoothSigma;
			for (size_t k = 0; k < nq; ++k) {
				float sx = 0.0f, sy = 0.0f, sw = 0.0f;
				for (size_t j = 0; j < nq; ++j) {
					const float ds = std::fabs(arc[j] - arc[k]);
					if (ds > cutoff) continue;
					const float w = std::exp(-0.5f * (ds / kNavBendSmoothSigma) * (ds / kNavBendSmoothSigma));
					sx += w * q[j].x;
					sy += w * q[j].y;
					sw += w;
				}
				smoothQ[k] = sw > 0.0f ? P2{sx / sw, sy / sw} : q[k];
			}
			for (size_t k = 1; k + 1 < nq; ++k) {
				const float w = BankSmooth(arc[k] / kNavBendBlendFront) *
				                BankSmooth((total - arc[k]) / kNavBendBlendBack);
				q[k].x += w * (smoothQ[k].x - q[k].x);
				q[k].y += w * (smoothQ[k].y - q[k].y);
			}
		}
		auto outlet = [&](size_t i,size_t j,bool water) {
            if(i<n && j<n) mainPath.outlets.push_back({i,wrapDelta(centre[j].x-centre[i].x),centre[j].y-centre[i].y,water});
        };
        for(size_t k=1;k<order.size();++k) {
            outlet(order[k-1],order[k],false);
            outlet(order[k],order[k-1],false);
        }
        if(frontWet) outlet(order.front(),frontReceiver,true);
        if(backWet) outlet(order.back(),backReceiver,true);
        mainPath.frontWater = frontWet;
		mainPath.joinsStem = join!=nullptr;
		mainPath.backWater = backWet;
		mainPath.frontReceiver = frontReceiver;
		mainPath.backReceiver = backReceiver;
		const std::set<size_t> receivers{frontReceiver, backReceiver};
		const auto wetCells = BuildGreatHexes(recs, w, h, g, false, &receivers);
		mainPath.waterPriority = 0;
		{
			const size_t np = mainPath.pts.size();
			std::vector<float> arc(np, 0.0f);
			for (size_t k = 1; k < np; ++k) {
				const float dx = wrapDelta(mainPath.pts[k].x - mainPath.pts[k - 1].x);
				const float dy = mainPath.pts[k].y - mainPath.pts[k - 1].y;
				arc[k] = arc[k - 1] + std::sqrt(dx * dx + dy * dy);
			}
			const float total = arc.empty() ? 0.0f : arc.back();
			// Round off only the submerged tip. Leave a full opening where
			// a lake or shallow coast has less than one fade length of water.
			bool submergedFade[2]={false,false};
			for (int side=0;side<2;++side) {
				if (!(side?backWet:frontWet)) continue;
				if (!SubmergedMouth(g,mainPath,side!=0)) continue;
				submergedFade[side]=true;
				for (size_t j=0;j<np;++j) {
					const size_t i=side?np-1-j:j;
					const float t=(side?total-arc[i]:arc[i])/kWaterEndFade;
					if (t>=1) break;
					mainPath.scale[i]*=std::sqrt(0.02f+0.98f*t*(2-t));
				}
			}
			for (float s : arc) {
				const float t = total > 1e-6f ? s / total : 0.0f;
				const float a = extendFront ? 0.48f : 0.0f;
				float u = a + (0.72f - a) * t;
				if (extendFront) {
					const float endU = frontStock ? kStockJoinU : (frontWet ? (submergedFade[0]?1.f:.5f) : 0.0f);
					u += (endU - u) * junction::endBlend(s, frontWet ? kWaterEndFade : kStockJoinOverlap);
				}
				if (extendBack) {
					const float endU = backStock ? kStockJoinU : (backWet ? (submergedFade[1]?1.f:.5f) : 0.0f);
					u += (endU - u) * junction::endBlend(total - s, backWet ? kWaterEndFade : kStockJoinOverlap);
				}
				if (join) u += (uvFront - u) * junction::endBlend(total - s, 16.0f);
				else if (!extendBack) u *= BankSmooth((total - s) / 16.0f);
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
		if (join) {
			auto& z = mainPath.zOverride;
			for (size_t k = 0; k < z.size(); ++k) {
				const P2 q = mainPath.pts[k];
				const float d=std::hypot(wrapDelta(q.x-join->x),q.y-join->y);
				z[k] += (joinZ - z[k]) * junction::endBlend(d,20.f);
				// Keep the flat end of a tributary inside the receiving
				// channel even when the crossing is nearly tangential.
				mainPath.scale[k]*=0.18f+0.82f*BankSmooth(d/13.f);
			}
		}
		// Stage 2C navigable width: widen the interior of the main stem only.
		// Keep stock joins, mouth flares and end tapers at their original
		// width, then blend to the navigable band so junctions stay smooth.
		if (UnifiedRiversEnabled() && mainPath.pts.size() > 2) {
			const size_t np = mainPath.pts.size();
			std::vector<float> arc(np, 0.0f);
			for (size_t k = 1; k < np; ++k) {
				const float dx = wrapDelta(mainPath.pts[k].x - mainPath.pts[k - 1].x);
				const float dy = mainPath.pts[k].y - mainPath.pts[k - 1].y;
				arc[k] = arc[k - 1] + std::sqrt(dx * dx + dy * dy);
			}
			const float total = arc.back();
			const float frontKeep = frontStock ? kNavStockKeep : (frontWet ? kNavMouthKeep : kNavTaperKeep);
			const float backKeep = backStock ? kNavStockKeep : (backWet ? kNavMouthKeep : kNavTaperKeep);
			for (size_t k = 0; k < np; ++k) {
				const float dFront = arc[k] - frontKeep;
				const float dBack = total - arc[k] - backKeep;
				float w = 1.0f;
				if (dFront < kNavEndBlend) w = (std::min)(w, BankSmooth(dFront / kNavEndBlend));
				if (dBack < kNavEndBlend) w = (std::min)(w, BankSmooth(dBack / kNavEndBlend));
				if (w <= 0.0f) continue;
				const float nominal = kRibbonWidth * mainPath.scale[k];
				const float target = (std::max)(kNavMinWidth, (std::min)(kNavMaxWidth, kNavWidthScale * nominal));
				const float targetScale = target / kRibbonWidth;
				mainPath.scale[k] += (targetScale - mainPath.scale[k]) * w;
			}
		}
		// Reconnect surviving thin rivers that end at a vertex of the chain:
		// each gets a tapered connector from the thin-river end into the main
		// ribbon, heading downstream along the main bank.
		const size_t inletStart=out.size();
		for (size_t oi = 0; oi < order.size(); ++oi) {
			const size_t ti = order[oi];
			const size_t before=out.size();
			addThinRiverBranches(mainPath, ti, out);
			if (!oi && frontStock && out.size()==before+1 && UnifiedRiversEnabled() &&
			    !BuildSourceFork(mainPath,out.back()))
					RNote("Great River: source fork fallback plot=(%zu,%zu)",ti%w,ti/w);
		}
		if (UnifiedRiversEnabled() && backStock && !extendFront && out.size()>inletStart) {
			// A landlocked chain may be walked from the blind end. Shape
			// its two live inlets in the same orientation as a source fork.
			RiverPath reversed=mainPath;
			std::reverse(reversed.pts.begin(),reversed.pts.end());
			std::reverse(reversed.scale.begin(),reversed.scale.end());
			std::reverse(reversed.zOverride.begin(),reversed.zOverride.end());
			std::reverse(reversed.uvAlong.begin(),reversed.uvAlong.end());
			for (size_t j=inletStart;j<out.size();++j)
				if (BuildSourceFork(reversed,out[j])) {
					mainPath=std::move(reversed);
					break;
				}
		}
		if (UnifiedRiversEnabled() && inletStart<out.size()) {
			const auto trunk=BuildBankSections(mainPath,g);
			for (size_t j=inletStart;j<out.size();++j)
				if (out[j].waterPriority==2 && out[j].forkBanks.empty() && !RoundInlet(out[j],trunk,g))
					RNote("Great River: inlet fallback dock=(%.2f,%.2f)",out[j].pts.front().x,out[j].pts.front().y);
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

		auto degreeOf = [&](size_t tile) {
			int dg = 0;
			for (int d = 0; d < 6; ++d) if (adj[tile * 6 + d] >= 0) ++dg;
			return dg;
		};
		size_t degreeSum=0;
		for (size_t tile:comp) degreeSum+=degreeOf(tile);
		if (degreeSum/2>=comp.size())
			RNote("Great River: cyclic component at (%zu,%zu), BFS omits %zu edges",start%w,start/w,degreeSum/2-comp.size()+1);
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
			// Prefer a reachable lake or stock edge, then the lowest inland end.
			float best = 1e30f;
			for (size_t tile : comp) {
				bool wet = false, stock = false;
				if (degreeOf(tile) == 1)
					for (int d = 0; d < 6; ++d) {
						const int32_t j = adj[tile*6+d];
						if (j >= 0) { leafExtension(tile, j, wet, nullptr, stock, nullptr); break; }
					}
				const float score = RiverTerrainZ(g, centre[tile]) +
				    (wet ? 0 : stock ? 1000 : degreeOf(tile) <= 1 ? 2000 : 3000);
				if (score < best) { best = score; mouth = tile; }
			}
			RNote("Great River: no large outlet, using (%zu,%zu), tiles=%zu", mouth%w, mouth/w, comp.size());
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
		// Walk the BFS tree deepest leaf first. Each subsequent arm stops
		// on an existing sampled section instead of duplicating the trunk.
		std::set<size_t> parents, covered;
		for (size_t tile : comp) if (tile != mouth) parents.insert(size_t(parent[tile]));
		std::vector<size_t> sources;
		for (size_t tile : comp) if (!parents.count(tile)) sources.push_back(tile);
		std::stable_sort(sources.begin(), sources.end(), [&](size_t a, size_t b) { return dist[a] > dist[b]; });
		++chainNo;
		const size_t pathsBefore = paths.size();
		float zMin = 1e30f, zMax = -1e30f;
		for (size_t source : sources) {
			std::vector<size_t> order;
			for (int64_t cur = source; cur >= 0; cur = parent[size_t(cur)]) {
				order.push_back(size_t(cur));
				if (covered.count(size_t(cur))) break;
			}
			const size_t last = order.back();
			const bool joining = covered.count(last) != 0;
			P2 target = centre[last];
			float z = 0, u = 0, best = 1e30f;
			if (joining) for (size_t pi = pathsBefore; pi < paths.size(); ++pi) {
				const auto& path = paths[pi];
				if (path.waterPriority != 0) continue;
				for (size_t k = 0; k < path.pts.size(); ++k) {
					const P2 q = path.pts[k];
					const float d = std::hypot(wrapDelta(q.x-centre[last].x), q.y-centre[last].y);
					if (d < best) { best = d; target = q; z = path.zOverride[k]; u = alongAt(path,k); }
				}
			}
			auto connects = [&](size_t a, size_t b) {
				bool wet = false, stock = false;
				leafExtension(a,b,wet,nullptr,stock,nullptr);
				return wet || stock;
			};
			const bool front = order.size()>1 && connects(source,order[1]);
			const bool back = !joining && order.size()>1 && connects(last,order[order.size()-2]);
			std::vector<float> bs(order.size(), 1.0f);
			bs[0] = kUpstreamLeafScale;
			if (bs.size()>1) bs[1] = kUpstreamPrevScale;
			const size_t before = paths.size();
			makeChainPath(order, bs, front, back, joining ? u : 0.0f, joining ? &target : nullptr, z, paths);
			if (paths.size() > before) covered.insert(order.begin(),order.end());
			else RNote("Great River: failed arm (%zu,%zu) length=%zu",source%w,source/w,order.size());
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

struct StemRange { uint32_t begin,end; bool joins; };

// Clip only secondary wide arms, after stock stitching has consumed the
// six-vertex quads. Preserve the existing indices on all untouched edges.
inline size_t ClipWideJoins(c5r::water::Mesh& mesh,const std::vector<StemRange>& stems)
{
	if (std::none_of(stems.begin(),stems.end(),[](const StemRange& s){return s.joins;})) return 0;
	uint32_t previous=0;
	for (const auto& stem:stems) {
		if (stem.begin<previous || stem.end<stem.begin || stem.end>mesh.vb.size()/32 ||
		    stem.end>mesh.ib.size()/4 || stem.begin%3 || stem.end%3) {
			RNote("Great River: invalid stem ranges, skipping clip");
			return 0;
		}
		previous=stem.end;
	}
	using namespace junction;
	Coverage coverage;
	std::vector<std::vector<Triangle>> groups(stems.size());
	std::vector<uint8_t> keep;
	std::map<Vertex,uint32_t> ids;
	size_t removed=0;
	for (size_t offset=0;offset+12<=mesh.ib.size();offset+=12) {
		uint32_t index[3];
		std::memcpy(index,mesh.ib.data()+offset,12);
		// Wide stems are emitted first. Connector cuts, fans and stock
		// triangles follow them, even if they reference only stem vertices.
		const size_t lo=offset/4;
		const auto it=std::lower_bound(stems.begin(),stems.end(),lo,
		    [](const StemRange& range,size_t i){return range.end<=i;});
		if (it==stems.end() || lo<it->begin || (std::min)({index[0],index[1],index[2]})<it->begin || (std::max)({index[0],index[1],index[2]})>=it->end) {
			keep.insert(keep.end(),mesh.ib.data()+offset,mesh.ib.data()+offset+12);
			continue;
		}
		Triangle tri;
		for (size_t i=0;i<3;++i) {
			std::memcpy(tri[i].data(),mesh.vb.data()+32*index[i],32);
			if (it->joins) ids.emplace(tri[i],index[i]);
		}
		groups[it-stems.begin()].push_back(tri);
		if (!it->joins) keep.insert(keep.end(),mesh.ib.data()+offset,mesh.ib.data()+offset+12);
	}
    const auto clippedBegin = uint32_t(keep.size()/4);
	for (size_t j=0;j<groups.size();++j) {
		float area=0,visible=0;
		if (stems[j].joins) for (const auto& t:groups[j]) area+=std::fabs(side(t[0],t[1],t[2]));
		coverage.append(groups[j],[&](const Triangle& t) {
			if (!stems[j].joins) return;
			visible+=std::fabs(side(t[0],t[1],t[2]));
			for (const auto& v:t) {
				const auto id=ids.emplace(v,uint32_t(mesh.vb.size()/32));
				if (id.second) {
					auto p=reinterpret_cast<const uint8_t*>(v.data());
					mesh.vb.insert(mesh.vb.end(),p,p+32);
				}
				auto p=reinterpret_cast<const uint8_t*>(&id.first->second);
				keep.insert(keep.end(),p,p+4);
			}
		});
		if (area>visible+0.01f) ++removed;
	}
    mesh.clippedStemIndices = {clippedBegin,uint32_t(keep.size()/4)};
	mesh.ib.swap(keep);
	for (auto& draw:mesh.draws) draw.indexCount=uint32_t(mesh.ib.size()/4);
	return removed;
}

// One solved river geometry, consumed by the water mesh, the terrain carve,
// the bank decals and the offline snapshot.  Terrain heights and water levels
// are solved once from the pre-carve field; later stages never call BuildPaths
// again and never re-estimate the surface from the carved bed.
struct RiverInletPatch {
	size_t trunk=0, first=0, last=0, side=0, inlet=0, cut=0;
	std::vector<std::array<std::array<float,3>,3>> triangles;
};

struct RiverPlan {
	std::vector<RiverPath> paths;
	// The smooth stem centreline of every path before SyncPlanSectionsFromMesh
	// replaces the section centres with the bank-to-bank mesh midpoints. The
	// moving-ship corridor uses it so a straight reach stays straight instead
	// of following the bank-width wave.
	std::vector<std::vector<P2>> stemPoints;
	std::vector<P2> docks;
	std::vector<std::vector<BankSection>> sections;
	std::vector<std::vector<std::array<float, 2>>> junctionBanks;
	std::vector<std::vector<std::array<float, 2>>> openingBanks;
	std::vector<RiverInletPatch> inletPatches;
	std::vector<std::pair<P2, P2>> connectors;
	std::vector<uint32_t> mainStations;
	std::vector<StemRange> stems;
	std::vector<size_t> ribbonStarts;
	// Generated ribbon start slot for each path (size_t(-1): no ribbon).
	std::vector<size_t> ribbonStartByPath;
};

// Expansion can move the bank far upstream of the original branch root.
// Open only the side actually crossed by a tributary, before generating UVs
// and painting the beach. Work in the bank's local copy of the wrapped map.
inline void OpenPoolInlets(RiverPlan& plan,float period)
{
    auto local=[&](float x){ return period>0 ? x-period*std::round(x/period) : x; };
    for(size_t i=0;i<plan.sections.size();++i) {
        if(plan.paths[i].waterPriority!=0) continue;
        const auto& row=plan.sections[i];
        for(size_t j=0;j<row.size();++j) {
            const auto& b=row[j];
            if(b.pool<=0.f) continue;
            for(int side=0;side<2;++side) {
                float offset=side ? -b.rightHalf() : b.leftHalf();
                P2 edge{b.centre.x+offset*b.normal.x,b.centre.y+offset*b.normal.y};
                auto& open=plan.junctionBanks[i][j][side];
                for(size_t k=0;k<plan.sections.size();++k) {
                    if(plan.paths[k].waterPriority!=2) continue;
                    const auto& feed=plan.sections[k];
                    if(feed.size()<2 || std::fabs(local(feed.front().centre.x-edge.x))>96.f ||
                       std::fabs(feed.front().centre.y-edge.y)>96.f) continue;
                    for(size_t n=1;n<feed.size();++n) {
                        const auto& a=feed[n-1];
                        const auto& c=feed[n];
                        float dx=local(c.centre.x-a.centre.x),dy=c.centre.y-a.centre.y;
                        float x=local(edge.x-a.centre.x),y=edge.y-a.centre.y;
                        float len2=dx*dx+dy*dy;
                        if(len2<1e-6f) continue;
                        float t=(x*dx+y*dy)/len2;
                        if(t<0 || t>1) continue;
                        float z=a.surfaceZ+t*(c.surfaceZ-a.surfaceZ);
                        if(std::fabs(z-b.surfaceZ)>1.f) continue;
                        float dist=std::hypot(x-t*dx,y-t*dy);
                        float half=(std::min)(a.leftHalf(),a.rightHalf());
                        open=(std::max)(open,BankSmooth((half+1.4f-dist)/2.f));
                    }
                }
            }
        }
    }
}

// After planar stock welding, trim tributaries against the
// expanded pool. Never subdivide the receiving faces: the inlet atlas uses
// coincident whole edges to distinguish banks from interior diagonals.
inline size_t ClipPoolFeeders(c5r::water::Mesh& mesh,const RiverPlan& plan)
{
    using namespace junction;
    if(mesh.draws.size()!=1 || mesh.canalLast || mesh.stride!=32 ||
       mesh.indexFormat!=DXGI_FORMAT_R32_UINT || mesh.ib.size()%12 ||
       plan.ribbonStartByPath.size()!=plan.paths.size()) return 0;
    const size_t count=mesh.vb.size()/32;
    std::vector<unsigned char> role(count);
    bool pool=false,feeder=false;
    for(size_t i=0;i<plan.paths.size();++i) {
        const size_t start=plan.ribbonStartByPath[i];
        if(start>=count || i>=plan.sections.size()) continue;
        const auto& row=plan.sections[i];
        const int priority=plan.paths[i].waterPriority;
        if(priority!=0 && priority!=2) continue;
        for(size_t j=1;j<row.size();++j) {
            const size_t begin=start+6*(j-1);
            if(begin+6>count) break;
            if(priority==0 && row[j-1].pool<=0 && row[j].pool<=0) continue;
            std::fill_n(role.begin()+begin,6,priority==0?1:2);
            pool|=priority==0;
            feeder|=priority==2;
        }
    }
    if(!pool || !feeder) return 0;
    // End a submerged connector at the first complete crossing. Clipping
    // the rest through each pool diagonal creates disconnected slivers.
    auto vertex=[&](size_t k) {
        Vertex v;
        std::memcpy(v.data(),mesh.vb.data()+32*k,32);
        return v;
    };
    std::vector<Triangle> joins;
    std::vector<c5r::water::Mesh::Inlet> poolInlets;
    std::vector<bool> tail(count);
    std::map<size_t,float> bankMask;
    for(size_t i=0;i<plan.paths.size();++i) {
        if(plan.paths[i].waterPriority!=2 || i>=plan.sections.size()) continue;
        const size_t start=plan.ribbonStartByPath[i], n=plan.sections[i].size();
        if(start>=count || n<5 || (n-1)>(count-start)/6) continue;
        const size_t end=start+6*(n-1);
        bool joined=false;
        for(size_t j=0;j<plan.paths.size() && !joined;++j) {
            const size_t trunk=plan.ribbonStartByPath[j];
            if(plan.paths[j].waterPriority!=0 || trunk>=count || j>=plan.sections.size()) continue;
            const size_t rows=plan.sections[j].size();
            if(rows<3 || rows-1>(count-trunk)/6) continue;
            for(size_t bank=0;bank<2 && !joined;++bank) {
                size_t hit[2]={end,end},lip[2]={};
                auto rim=[&](size_t k){return vertex(trunk+6*k+bank);};
                for(size_t k=0;k+2<rows;++k) {
                    if(role[trunk+6*k]!=1) continue;
                    auto a=rim(k),b=rim(k+1);
                    for(size_t s=0;s<2;++s) for(size_t q=start;q<hit[s] && q+6<end;q+=6) {
                        auto u=vertex(q+s),w=vertex(q+6+s);
                        if(side(a,b,u)*side(a,b,w)>0 || side(u,w,a)*side(u,w,b)>0) continue;
                        float du=side(a,b,u),dw=side(a,b,w);
                        if(std::fabs(du-dw)<1e-5f || std::fabs(u[2]-a[2])>1.f) continue;
                        // Choose the outer station, never a new point inside
                        // the bank edge. Both meshes then share exact XYZ.
                        hit[s]=q;
                        lip[s]=k+(side(u,w,b)*(s?-1.f:1.f)>0 ? 1:0);
                    }
                }
                size_t cut=(std::min)(hit[0],hit[1]);
                if(hit[0]==end || hit[1]==end || cut<start+6 ||
                   (std::max)(hit[0],hit[1])+12>=end || lip[0]==lip[1]) continue;
                // Do not truncate a through-channel crossing a different
                // reservoir. The original tip must terminate at this stem.
                auto tip=vertex(end-4),other=vertex(end-1);
                bool terminates=false;
                for(size_t k=0;k+1<rows && !terminates;++k) {
                    auto a=rim(k),b=vertex(trunk+6*k+1-bank);
                    const float dx=b[0]-a[0],dy=b[1]-a[1];
                    const float x=.5f*(tip[0]+other[0])-a[0],y=.5f*(tip[1]+other[1])-a[1];
                    float u=(std::max)(0.f,(std::min)(1.f,(x*dx+y*dy)/(dx*dx+dy*dy+1e-8f)));
                    terminates=std::hypot(x-u*dx,y-u*dy)<4.f;
                }
                if(!terminates) continue;
                const size_t len=(std::max)(lip[0],lip[1])-(std::min)(lip[0],lip[1]);
                if(len>16) continue;
                cut-=6;
                auto left=vertex(cut),right=vertex(cut+1);
                std::vector<Vertex> edge;
                for(size_t k=0;k<=len;++k) {
                    auto v=rim(lip[1]<lip[0]?lip[1]+k:lip[1]-k);
                    // Follow the actual winding of the welded feeder. A
                    // hard-coded 0 -> 1 creates two opaque diagonal ridges.
                    const float t=float(k)/float(len);
                    v[6]=right[6]+t*(left[6]-right[6]);
                    edge.push_back(v);
                }
                std::vector<Triangle> patch;
                for(size_t k=0;k<len;++k)
                    patch.push_back({k<len/2?right:left,edge[k],edge[k+1]});
                patch.push_back({left,right,edge[len/2]});
                if(std::any_of(patch.begin(),patch.end(),[](const Triangle& f){
                    return side(f[0],f[1],f[2])<=1e-5f;
                })) continue;
                // The provisional mouth follows the pre-dam feeder. Remove
                // that downstream ghost and keep only the actual welded lip.
                for(size_t k=0;k+1<rows;++k) {
                    const size_t id=trunk+6*k+bank;
                    const auto v=rim(k);
                    const float outer=v[4]>.5f ? 1.f:0.f;
                    const size_t lo=(std::min)(lip[0],lip[1]),hi=lo+len;
                    if(k>lo && k<hi) {
                        // Match distance from the nearest bank on both sides
                        // of the lip, instead of stamping a full-opacity bar.
                        const float t=float(k-lo)/float(len);
                        const float depth=(std::min)(t,1.f-t);
                        bankMask[id]=outer>.5f ? 1.f-depth:depth;
                        continue;
                    }
                    if(bankMask.count(id) || v[6]==outer) continue;
                    for(size_t q=cut;q<end;q+=6) {
                        auto l=vertex(q),r=vertex(q+1);
                        if(std::hypot(.5f*(l[0]+r[0])-v[0],.5f*(l[1]+r[1])-v[1])<16.f) {
                            bankMask[id]=outer;
                            break;
                        }
                    }
                }
                std::fill(tail.begin()+cut+2,tail.begin()+end,true);
                // Bake the stock pass from the two real shoreline segments.
                // The enhanced pass still uses the continuous ribbon UVs.
                const float cx=.5f*(edge.front()[0]+edge.back()[0]);
                const float cy=.5f*(edge.front()[1]+edge.back()[1]);
                const float dx=.5f*(left[0]+right[0])-cx,dy=.5f*(left[1]+right[1])-cy;
                const float mag=std::hypot(dx,dy);
                if(mag>.01f) poolInlets.push_back({cx,cy,dx/mag,dy/mag,
                    .5f*std::hypot(left[0]-right[0],left[1]-right[1]),edge[len/2][5],true});
                joins.insert(joins.end(),patch.begin(),patch.end());
                joined=true;
            }
        }
    }
    std::vector<Triangle> surface,arms;
    std::vector<uint8_t> keep;
    keep.reserve(mesh.ib.size());
    auto range=mesh.clippedStemIndices;
    size_t skipped=0;
    for(size_t off=0;off<mesh.ib.size();off+=12) {
        uint32_t id[3];
        std::memcpy(id,mesh.ib.data()+off,12);
        if(id[0]>=count || id[1]>=count || id[2]>=count) return 0;
        const bool clipped=off/4>=range.begin && off/4<range.end;
        const bool branch=!clipped && role[id[0]]==2 && role[id[1]]==2 && role[id[2]]==2;
        if(branch || (role[id[0]]==1 && role[id[1]]==1 && role[id[2]]==1)) {
            Triangle tri;
            for(int k=0;k<3;++k) std::memcpy(tri[k].data(),mesh.vb.data()+32*id[k],32);
            if(!branch) surface.push_back(tri);
            else if(!tail[id[0]] && !tail[id[1]] && !tail[id[2]]) arms.push_back(tri);
        }
        if(!branch) keep.insert(keep.end(),mesh.ib.data()+off,mesh.ib.data()+off+12);
        else if(off/4<range.begin) skipped+=3;
    }
    if(surface.empty() || arms.empty()) return 0;
    Coverage coverage;
    coverage.append(surface,[](const Triangle&){});
    std::vector<Triangle> visible;
    coverage.append(arms,[&](const Triangle& t){visible.push_back(t);});
    if(visible==arms && joins.empty()) return 0;
    visible.insert(visible.end(),joins.begin(),joins.end());
    mesh.inlets.insert(mesh.inlets.end(),poolInlets.begin(),poolInlets.end());
    for(const auto& m:bankMask) std::memcpy(mesh.vb.data()+32*m.first+24,&m.second,4);
    // Break the long interpolation across widened water. Both faces of
    // each cross edge use the exact same two vertices. Never split a bank.
    std::map<std::pair<uint32_t,uint32_t>,std::array<uint32_t,2>> cuts;
    std::vector<uint8_t> refined,plain;
    if(!bankMask.empty() && range.begin==range.end) {
        range.begin=range.end=uint32_t(keep.size()/4);
        skipped=0;
    }
    const size_t before=range.begin-skipped;
    size_t removed=0;
    auto emit=[&](uint32_t a,uint32_t b,uint32_t c) {
        uint32_t tri[]={a,b,c};
        auto p=reinterpret_cast<const uint8_t*>(tri);
        refined.insert(refined.end(),p,p+12);
    };
    for(size_t off=0;off<keep.size();off+=12) {
        uint32_t ix[3];std::memcpy(ix,keep.data()+off,12);
        int lone=-1;
        if(off/4<before && !bankMask.empty()) for(int k=0;k<3;++k) {
            const auto a=ix[k],b=ix[(k+1)%3],c=ix[(k+2)%3];
            if(role[a]==2 || role[b]==2 || role[c]==2) continue;
            const bool l=vertex(a)[4]>.5f;
            if(l!=(vertex(b)[4]>.5f) && l!=(vertex(c)[4]>.5f)) lone=k;
        }
        if(lone<0) {plain.insert(plain.end(),keep.data()+off,keep.data()+off+12);continue;}
        auto a=ix[lone],b=ix[(lone+1)%3],c=ix[(lone+2)%3];
        auto split=[&](uint32_t b) {
            std::array<uint32_t,2> none={a,a};
            if(role[a]!=1 && role[b]!=1) return none;
            const auto key=std::minmax(a,b);
            auto l=vertex(key.first),r=vertex(key.second);
            float width=std::hypot(l[0]-r[0],l[1]-r[1]);
            if(width<18.f) return none;
            auto& pair=cuts[key];
            if(!pair[0]) for(int k=0;k<2;++k) {
                // At an inlet, shorten the fade at the centre and graduate
                // it across the shoulders. Both incident faces share this cut.
                const auto& nearBank=k?r:l;
                const float open=1.f-std::fabs(2.f*nearBank[6]-1.f);
                const float f=(6.f-3.8f*BankSmooth(open))/width, u=k?1.f-f:f;
                Vertex v;
                for(int j=0;j<8;++j) v[j]=l[j]+u*(r[j]-l[j]);
                const float depth=(std::min)(.36f,6.f/width+.016f*(width-18.f));
                v[6]=nearBank[4]>.5f ? 1.f-depth:depth;
                pair[k]=uint32_t(mesh.vb.size()/32);
                auto p=reinterpret_cast<const uint8_t*>(v.data());
                mesh.vb.insert(mesh.vb.end(),p,p+32);
            }
            auto order=pair;
            if(a>b) std::swap(order[0],order[1]);
            return order;
        };
        const auto x=split(b),y=split(c);
        if(x[0]==a && y[0]==a){plain.insert(plain.end(),keep.data()+off,keep.data()+off+12);continue;}
        if(x[0]==a){emit(a,b,y[0]);emit(y[0],b,y[1]);emit(y[1],b,c);}
        else if(y[0]==a){emit(a,x[0],c);emit(x[0],x[1],c);emit(x[1],b,c);}
        else {
            emit(a,x[0],y[0]);emit(x[0],x[1],y[1]);emit(x[0],y[1],y[0]);
            emit(x[1],b,c);emit(x[1],c,y[1]);
        }
        removed+=3;
    }
    if(!refined.empty()) {
        range.begin-=uint32_t(removed);
        range.end+=uint32_t(refined.size()/4)-uint32_t(removed);
        plain.insert(plain.end(),refined.begin(),refined.end());
        keep.swap(plain);
    }
    // Reuse original vertices, including the upstream stock weld. Preserve
    // the separate index interval used to classify clipped main stems.
    std::map<Vertex,uint32_t> ids;
    for(uint32_t i=0;i<count;++i) if(role[i]==2) {
        Vertex v;
        std::memcpy(v.data(),mesh.vb.data()+32*i,32);
        ids.emplace(v,i);
    }
    for(const auto& tri:visible) for(const auto& v:tri) {
        const auto entry=ids.emplace(v,uint32_t(mesh.vb.size()/32));
        if(entry.second) {
            auto data=reinterpret_cast<const uint8_t*>(v.data());
            mesh.vb.insert(mesh.vb.end(),data,data+32);
        }
        auto ptr=reinterpret_cast<const uint8_t*>(&entry.first->second);
        keep.insert(keep.end(),ptr,ptr+4);
    }
    mesh.ib.swap(keep);
    mesh.clippedStemIndices={range.begin-uint32_t(skipped),range.end-uint32_t(skipped)};
    mesh.draws[0].indexCount=uint32_t(mesh.ib.size()/4);
    mesh.draws[0].vertexCount=uint32_t(mesh.vb.size()/32);
    return arms.size();
}

inline void BuildRiverPlan(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                           const c5r::heightfield::HeightGrid& g, RiverPlan& plan,
                           bool includeThinRivers = false)
{
	plan = RiverPlan();
	BuildPaths(recs, n, w, h, g, plan.paths, &plan.docks, includeThinRivers);
	std::stable_sort(plan.paths.begin(), plan.paths.end(), [](const RiverPath& a, const RiverPath& b) {
		return a.waterPriority < b.waterPriority;
	});
	plan.sections.resize(plan.paths.size());
	plan.junctionBanks.resize(plan.paths.size());
	for (size_t i = 0; i < plan.paths.size(); ++i) {
		const RiverPath& rp = plan.paths[i];
		plan.sections[i] = BuildBankSections(rp, g);
		if (rp.waterPriority == 0)
			plan.junctionBanks[i] = JunctionBankWeights(rp, plan.sections[i], plan.paths);
		else
			plan.junctionBanks[i].assign(plan.sections[i].size(), {0.0f, 0.0f});
		if (rp.waterPriority <= 1) plan.mainStations.push_back(static_cast<uint32_t>(plan.sections[i].size()));
		if (rp.waterPriority == 2 && rp.pts.size() >= 2)
			plan.connectors.push_back({rp.pts.front(), rp.pts.back()});
	}
	// Keep the pre-bank-shift stem for the moving-ship corridor (BuildShipAnchors).
	plan.stemPoints.resize(plan.paths.size());
	for (size_t i = 0; i < plan.paths.size(); ++i)
		plan.stemPoints[i] = plan.paths[i].pts;
}

// Build the generated water mesh from an already solved plan.  Fills the
// ribbon/stem ranges attached to the plan for the later stock stitch and clip.
inline void BuildMeshFromPlan(RiverPlan& plan, c5r::water::Mesh& out,
                              std::vector<P2>* stockDocks = nullptr, std::vector<uint32_t>* mainStations = nullptr,
                              std::vector<std::pair<P2, P2>>* connectors = nullptr,
                              std::vector<StemRange>* stems = nullptr, std::vector<size_t>* ribbonStarts = nullptr)
{
	out = c5r::water::Mesh();
	plan.stems.clear();
	plan.ribbonStarts.clear();
	plan.ribbonStartByPath.assign(plan.paths.size(), size_t(-1));
	if (stockDocks) *stockDocks = plan.docks;
	if (mainStations) *mainStations = plan.mainStations;
	if (connectors) *connectors = plan.connectors;
	junction::Coverage coverage;
	for (size_t pi = 0; pi < plan.paths.size(); ++pi) {
		const RiverPath& rp = plan.paths[pi];
		const auto& sections = plan.sections[pi];
		if (sections.size() > 1) {
			plan.ribbonStartByPath[pi] = out.vb.size() / 32;
			plan.ribbonStarts.push_back(out.vb.size() / 32);
		}
		if (rp.waterPriority == 0) {
			const uint32_t start = uint32_t(out.vb.size() / 32);
			// Keep the provisional ramp for unfitted junctions. A successful
			// weld replaces it using the final opening, including its shoulders.
			AppendRibbon(out, coverage, rp, sections, &plan.junctionBanks[pi], nullptr, false);
			plan.stems.push_back({start, uint32_t(out.vb.size() / 32), rp.joinsStem});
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
	if (stems) *stems = plan.stems;
	if (ribbonStarts) *ribbonStarts = plan.ribbonStarts;
}

// Freeze the plan's cross sections from the final planar water mesh (after
// AppendStockThinRiverMesh and ClipWideJoins, before the terrain carve). Only
// centre, normal, scale and the symmetric bank factors are updated; along,
// surfaceZ, bend and all path flags keep their pre-carve values.
inline void SyncPlanSectionsFromMesh(RiverPlan& plan, const c5r::water::Mesh& mesh,
                                     const std::vector<RiverInletPatch>* patches=nullptr)
{
	if (mesh.stride != 32 || plan.ribbonStartByPath.size() != plan.paths.size()) return;
	const float* vb = reinterpret_cast<const float*>(mesh.vb.data());
	const size_t vertices = mesh.vb.size() / 32;
	for (size_t pi = 0; pi < plan.paths.size(); ++pi) {
		const size_t start = plan.ribbonStartByPath[pi];
		if (start == size_t(-1) || pi >= plan.sections.size()) continue;
		auto& sec = plan.sections[pi];
		const size_t n = sec.size();
		if (n < 2) continue;
		const size_t need = start + 6 * (n - 1) + 2;
		if (need > vertices) continue;
		for (size_t k = 0; k < n; ++k) {
			const size_t lSlot = k == 0 ? start : start + 6 * (k - 1) + 5;
			const size_t rSlot = k == 0 ? start + 1 : start + 6 * (k - 1) + 2;
			if (lSlot >= vertices || rSlot >= vertices) continue;
			const P2 L{vb[8 * lSlot], vb[8 * lSlot + 1]};
			const P2 R{vb[8 * rSlot], vb[8 * rSlot + 1]};
			const float dx = L.x - R.x, dy = L.y - R.y;
			const float len = std::hypot(dx, dy);
			if (len < 1e-5f) continue;
			sec[k].centre = {(L.x + R.x) * 0.5f, (L.y + R.y) * 0.5f};
			sec[k].normal = {dx / len, dy / len};
			sec[k].scale = len / (2.0f * kRibbonHalfWidth);
			sec[k].leftFactor = 1.0f;
			sec[k].rightFactor = 1.0f;
			if (k < plan.paths[pi].pts.size()) plan.paths[pi].pts[k] = sec[k].centre;
			if (k < plan.paths[pi].scale.size()) plan.paths[pi].scale[k] = sec[k].scale;
		}
	}
	plan.inletPatches.clear();
	plan.openingBanks.clear();
	if (!patches || patches->empty()) return;
	plan.openingBanks.resize(plan.sections.size());
	for (const auto& patch : *patches) {
		if (patch.trunk>=plan.sections.size() || patch.inlet>=plan.sections.size()) continue;
		const auto& trunk=plan.sections[patch.trunk];
		const auto& inlet=plan.sections[patch.inlet];
		if (patch.first>=patch.last || patch.last>=trunk.size() || patch.cut>=inlet.size() || patch.side>1) continue;
		plan.inletPatches.push_back(patch);
		auto& bank=plan.openingBanks[patch.trunk];
		bank.resize(trunk.size());
		for (size_t j=0;j<trunk.size();++j) {
			const float s=trunk[j].along;
			if (j>=patch.first && j<=patch.last) {
				const float edge=float((std::min)(j-patch.first,patch.last-j));
				bank[j][patch.side]=(std::max)(bank[j][patch.side],BankSmooth(edge/6.f));
				// The inner rim is water, not an old bank. Keep the two outer
				// endpoints' original bank and ease the slope into the opening.
				if (j>patch.first && j<patch.last)
					plan.junctionBanks[patch.trunk][j][patch.side]=1.f;
			} else {
				const float dist=(std::max)({0.f,trunk[patch.first].along-s,s-trunk[patch.last].along});
				bank[j][patch.side]=(std::max)(bank[j][patch.side],1.f-BankSmooth(dist/8.f));
			}
		}
		auto& shoulder=plan.openingBanks[patch.inlet];
		shoulder.resize(inlet.size());
		for (size_t j=0;j<=patch.cut;++j) {
			const float blend=1.f-BankSmooth((inlet[patch.cut].along-inlet[j].along)/12.f);
			for (auto& w:shoulder[j]) w=(std::max)(w,blend);
		}
	}
}

// Compatibility entry point used by the offline lab and tests: solve the
// plan and build the generated mesh in one call.
inline void BuildMesh(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                      const c5r::heightfield::HeightGrid& g, c5r::water::Mesh& out,
                      std::vector<P2>* stockDocks = nullptr, std::vector<uint32_t>* mainStations = nullptr,
                      std::vector<std::pair<P2, P2>>* connectors = nullptr,
                      std::vector<StemRange>* stems = nullptr, std::vector<size_t>* ribbonStarts = nullptr,
                      RiverPlan* solvedPlan = nullptr)
{
	const bool unified = UnifiedRiversEnabled();
	RNote("Great River: thin rivers: %s (SP_UNIFIED_RIVERS=%d)", unified ? "EXE strips appended to the unified mesh" : "stock EXE mesh kept alongside", (int)unified);
	RiverPlan plan;
	BuildRiverPlan(recs, n, w, h, g, plan, false);
	BuildMeshFromPlan(plan, out, stockDocks, mainStations, connectors, stems, ribbonStarts);
	if (solvedPlan) *solvedPlan = std::move(plan);
}

// Unified network: append the EXE's own thin-river strips (the output of its river pipeline,
// 32-byte vertices, pass 4) to our generated Great River mesh, so one mesh carries the whole
// network. At docks, collapse the obsolete dead-end flare under the connector.
// Preserve stock alpha and height outside matched caps, including estuaries.
struct SeamStats {
	size_t front=0, back=0, tails=0, flips=0, forks=0, patches=0;
};
// Planar stitching is frozen before the terrain carve; after the carve only
// the original stock vertices that need lifting are raised (Z only).
struct StockLift {
	std::vector<std::pair<uint32_t,uint32_t>> splitParents;
	uint32_t base=0;
	size_t vertices=0;
	std::vector<float> influence;
	std::vector<RiverInletPatch> inletPatches;
};
inline float RiverGroundZ(const c5r::heightfield::HeightGrid& g, float x, float y)
{
	if (g.h.empty() || g.samplesX == 0) return -1e30f;
	int c = static_cast<int>(std::lround((x + g.ox) / g.sx));
	const int r = static_cast<int>(std::lround((y + g.oy) / g.sy));
	if (r < 0 || r >= static_cast<int>(g.samplesY)) return g.waterZ;
	if (g.wrapX) { const int n = static_cast<int>(g.samplesX); c = ((c % n) + n) % n; }
	if (c < 0 || c >= static_cast<int>(g.samplesX)) return g.waterZ;
	return static_cast<float>(g.h[static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c)]) * (1.0f / 255.0f) * g.sz;
}
inline size_t AppendStockThinRiverMesh(c5r::water::Mesh& mesh, const c5r::water::Mesh& stock,
                                       const c5r::heightfield::HeightGrid& g, const std::vector<P2>& docks, SeamStats* stats=nullptr,
                                       const std::vector<size_t>* ribbonStarts=nullptr,
                                       StockLift* lift=nullptr, bool liftHeights=true)
{
	if (stats) *stats={};
	if (lift) *lift=StockLift();
	if (mesh.vb.empty() || mesh.ib.empty()) return 0;
	if (stock.vb.empty() || stock.ib.empty() || stock.stride != 32) return 0;
	if (mesh.stride != 32 || mesh.indexFormat != 42) return 0;
	const size_t nV = stock.vb.size() / 32;
	const float* sv = reinterpret_cast<const float*>(stock.vb.data());
	// Stitching rewrites slots of the original triangle list. Refuse a
	// clipped/deduplicated buffer before changing either vertex or index data.
	if (stock.vb.size()%64 || (stock.indexFormat!=42 && stock.indexFormat!=57) ||
	    stock.ib.size()%(stock.indexFormat==57?6:12)) return 0;
	if (mesh.vb.size()%192 || mesh.ib.size()!=mesh.vb.size()/8) {
		RNote("Great River: stitch requires original six-vertex quads");
		return 0;
	}
	for (size_t i=0;i<mesh.ib.size()/4;++i) {
		uint32_t id;
		std::memcpy(&id,mesh.ib.data()+4*i,4);
		if (id!=i) { RNote("Great River: stitch requires identity indices before clipping"); return 0; }
	}
	const uint32_t base = uint32_t(mesh.vb.size()/32);
	std::vector<size_t> starts;
	float* gv = reinterpret_cast<float*>(mesh.vb.data());
	auto point = [](const float* a) -> P2 {
		return {(a[0]+a[8])*0.5f,(a[1]+a[9])*0.5f};
	};
	auto dist = [](P2 a, P2 b) { return std::hypot(a.x-b.x,a.y-b.y); };
	const float period=c5r::arc::worldWidth(g);
	auto shiftTo=[&](float x,float target) {
		return period>0 ? period*std::round((target-x)/period) : 0.f;
	};
	auto nearby=[&](P2 a,P2 b) {
		a.x+=shiftTo(a.x,b.x);
		return dist(a,b);
	};
	if (ribbonStarts) {
		for (size_t k:*ribbonStarts) {
			if (k>=base || k%6 || (starts.empty()?k!=0:k<=starts.back())) return 0;
			starts.push_back(k);
		}
		if (starts.empty()) return 0;
	}
	for (size_t k=0;k<base;k+=6) {
		if (std::memcmp(gv+8*k,gv+8*(k+3),32) || std::memcmp(gv+8*(k+2),gv+8*(k+4),32)) {
			RNote("Great River: malformed ribbon quad at %zu",k);
			return 0;
		}
		if (!k || std::memcmp(gv+8*k,gv+8*(k-1),32) || std::memcmp(gv+8*(k+1),gv+8*(k-4),32)) {
			if (!ribbonStarts) starts.push_back(k);
			else if (!std::binary_search(starts.begin(),starts.end(),k)) return 0;
		}
	}
	starts.push_back(base);
	std::vector<uint8_t> remove(nV,0);
	SeamStats counts;
	std::set<size_t> joined, backJoined;
	std::map<size_t,size_t> frontStop;
	std::set<size_t> usedDocks, protectedRing;
	bool back=false;
	auto stitch = [&](size_t cap, size_t neck, size_t dockIndex, bool tail=false) {
		if (usedDocks.count(dockIndex) || remove[cap]) return false;
		const P2 dock=docks[dockIndex];
		// Match the overlap to its own water strip, including very short
		// stock rivers whose far end is already fading out.
		size_t first=base, last=base, cut=neck;
		float best=std::numeric_limits<float>::max(), shift=0;
		for (size_t r=1; r<starts.size(); ++r) {
			const size_t k=starts[r-1];
			const size_t end=starts[r];
			if ((back?backJoined:joined).count(k)) continue;
			const size_t tip=back?end-1:k;
			if (std::fabs(gv[8*tip+5]-(1-kStockJoinU))>0.002f) continue;
			const P2 head=back?P2{(gv[8*tip]+gv[8*(end-4)])*.5f,(gv[8*tip+1]+gv[8*(end-4)+1])*.5f}:point(gv+8*k);
			const float dockDistance=nearby(head,dock);
			if (dockDistance>21) continue;
			for (size_t off=0; off<=34 && (!tail || neck>=off+2); off+=2) {
				const size_t j=tail?neck-off:neck+off;
				if ((!tail && j+3>=nV) || remove[j]) break;
				const float* a=sv+8*j;
				const float* b=tail?a-16:a+16;
				if ((tail ? (a[5]<0.5f || b[5]>a[5]) : (a[5]>0.81f || b[5]<a[5])) ||
				    dist(point(a),point(b))>5) break;
				const float gap=nearby(head,point(a));
				if (gap>=8) continue;
				const float score=gap+.5f*dockDistance;
				if (score<best) {
					first=k; last=end; cut=j; best=score;
					shift=shiftTo(point(a).x,head.x);
				}
			}
		}
		if (first==base || remove[cut]) return false;
		// Opposing docks on a very short strip must retain both seam rings.
		for (size_t j=(std::min)(cap,cut);j<=(std::max)(cap,cut);j+=2)
			if (remove[j] || protectedRing.count(j)) return false;
		// Keep the captured strip in its own world copy. A wrapped seam
		// uses the generated end pair, translated by exactly one period.
		const float* raw=sv+8*cut;
		float local[16];
		std::copy_n(raw,16,local);
		local[0]+=shift; local[8]+=shift;
		const float* a=local;
		const P2 start=point(a);
		P2 prev=point(tail?raw-16:raw+16);
		prev.x+=shift;
		const float len=dist(start,prev);
		if (len<0.01f) return false;
		const P2 dir{(start.x-prev.x)/len,(start.y-prev.y)/len};
		// Walk either end inwards without reversing the stored quads.
		auto station=[&](size_t i){ return back ? last-(i-first) : i; };
		// Leave a tangent sample and, for two-ended runs, room for the
		// opposite seam. Never interpolate across a previously fitted ring.
		if(last-first<18) return false;
		size_t limit=last-12;
		if(back && joined.count(first)) limit=(std::min)(limit,first+last-frontStop.at(first)-6);
		else if(!back && std::fabs(gv[8*(last-1)+5]-(1-kStockJoinU))<=.002f)
			limit=(std::min)(limit,first+6*(((last-first)/6-1)/2));
		if(limit<first+6) return false;
		size_t stop=first+6;
		while (stop<limit && dist(point(gv+8*station(stop)),start)<17) stop+=6;
		const P2 finish=point(gv+8*station(stop)), next=point(gv+8*station(stop+6));
		const float chord=dist(start,finish), dl=dist(finish,next);
		if (dl<0.001f || chord<1.f || chord>25 ||
		    (finish.x-start.x)*dir.x+(finish.y-start.y)*dir.y<0.15f*chord) return false;
		const P2 tangent{(next.x-finish.x)/dl,(next.y-finish.y)/dl};
		const size_t count=(stop-first)/6;
		const bool reverse=(a[1]-start.y)*dir.x-(a[0]-start.x)*dir.y<0;
		const bool flip=a[8*int(reverse)+4]<0.5f;
		const float sign=tail?-1.0f:1.0f;
		if (back && joined.count(first) && station(stop)<=frontStop[first]) return false;
		const float phase=a[3]-sign*(gv[station(stop)*8+3]+kUv0AlongPerWorld*chord);
		// Interpolate each bank with matching end tangents. Reject any
		// inverted triangle before committing the patch.
		std::vector<std::array<float,8>> rings(2*(count+1));
		for (size_t j=0; j<=count; ++j) {
			const float t=float(j)/count, f=BankSmooth(t);
			for (int side=0; side<2; ++side) {
				auto& v=rings[j*2+side];
				const float* from=a+8*(side^int(reverse));
				const float* to=gv+8*(station(stop)+(side^int(back)));
				for (int c=0;c<8;++c) v[c]=from[c]+(to[c]-from[c])*f;
				const float h=chord*t*(1-t);
				v[0]+=h*((1-t)*dir.x-t*tangent.x);
				v[1]+=h*((1-t)*dir.y-t*tangent.y);
				// Keep ripple phase local, never sweep through the alpha atlas.
				if (!back) v[3]=from[3]-sign*kUv0AlongPerWorld*chord*t;
				else v[3]=from[3]+(to[3]-from[3])*t;
				for (int c : {4,6})
					v[c]=from[c]+((flip && !back?1-to[c]:to[c])-from[c])*f;
			}
		}
		auto area=[](const std::array<float,8>& x,const std::array<float,8>& y,const std::array<float,8>& z) {
			return (y[0]-x[0])*(z[1]-x[1])-(y[1]-x[1])*(z[0]-x[0]);
		};
		auto valid=[&]() {
			for (size_t j=0;j<count*2;j+=2)
				if (area(rings[j],rings[j+1],rings[j+3])<=.0001f ||
				    area(rings[j],rings[j+3],rings[j+2])<=.0001f) return false;
			return true;
		};
		if(!valid()) {
			// An acute bend can overshoot. Retry with straight banks,
			// keeping both seam rings and the existing texture coordinates.
			for(size_t j=1;j<count;++j) for(int s=0;s<2;++s) for(int c=0;c<2;++c)
				rings[2*j+s][c]=rings[s][c]+(rings[2*count+s][c]-rings[s][c])*float(j)/count;
			if(!valid()) return false;
		}
		for (size_t j=tail?cut+2:cap;j<(tail?cap+2:cut);++j) remove[j]=1;
		usedDocks.insert(dockIndex);
		protectedRing.insert(cut);
		counts.tails+=tail;
		counts.flips+=flip && !back;
		const int offsets[]={0,1,3,0,3,2};
		if (back) {
			++counts.back;
			backJoined.insert(first);
			// The opposite end may already own the UV phase and indices.
			// Reuse its boundary pair and touch only the last count quads.
			for (size_t j=0;j<count;++j) for (size_t k=0;k<6;++k) {
				const size_t slot=last-6*(j+1)+k, ring=2*j+3-offsets[k];
				uint32_t id;
				if (ring<2) id=shift!=0 ? uint32_t(last-(ring?1:4)) : base+uint32_t(cut+(ring^size_t(reverse)));
				else if (ring>=2*count && !joined.count(first))
					id=uint32_t(station(stop)-(ring%2?1:4));
				else id=uint32_t(last-6*(ring/2)+1-ring%2);
				std::memcpy(mesh.ib.data()+slot*4,&id,4);
				std::memcpy(gv+8*slot,rings[ring].data(),32);
			}
			return true;
		}
		++counts.front;
		joined.insert(first);
		frontStop[first]=stop;
		for (size_t k=stop;k<last;++k) {
			float* v=gv+8*k;
			v[3]=sign*v[3]+phase;
			if (flip) { v[4]=1-v[4]; v[6]=1-v[6]; }
			const uint32_t id=uint32_t(k-k%6+offsets[k%6]/2*6+offsets[k%6]%2);
			const uint32_t ref=id<last?id:uint32_t(last-(id==last?1:4));
			std::memcpy(mesh.ib.data()+4*k,&ref,4);
		}
		for (size_t j=0;j<count;++j) for (size_t k=0;k<6;++k) {
			const size_t slot=first+j*6+k, ring=2*j+offsets[k];
			const uint32_t id=ring<2 && shift==0 ? base+uint32_t(cut+(ring^size_t(reverse))) :
			    uint32_t(first+6*(ring/2)+ring%2);
			std::memcpy(mesh.ib.data()+slot*4,&id,4);
			if (ring<2*count) std::memcpy(gv+8*slot,rings[ring].data(),32);
		}
		return true;
	};
	// Stock cross sections are vertex pairs. U rises from 0 at the broad
	// cap to 0.5 at the body. Match the neck, not the displaced cap tip.
	std::vector<float> widths(nV, 1.0f), influence(nV, 0.0f);
	struct Candidate { float distance; size_t dock,neck; };
	std::vector<Candidate> candidates;
	auto tryDocks=[&](size_t cap,size_t end,bool tail) {
		candidates.clear();
		for(size_t di=0;di<docks.size();++di) {
			if(usedDocks.count(di)) continue;
			Candidate best{18.f,di,cap};
			for(size_t j=cap;j<=end;j+=2) {
				const float* a=sv+8*j;
				if(a[5]<.32f) continue;
				const float d=nearby(point(a),docks[di]);
				if(d<best.distance) best={d,di,j};
			}
			if(best.distance<18.f) candidates.push_back(best);
		}
		std::stable_sort(candidates.begin(),candidates.end(),[](const Candidate& a,const Candidate& b) {
			return a.distance<b.distance;
		});
		for(const auto& c:candidates)
			if(stitch(cap,c.neck,c.dock,tail)) return true;
		return false;
	};
	for (int pass=0;pass<2;++pass) {
		back=pass!=0;
		for (size_t i = 0; i + 1 < nV; i += 2) {
			if (sv[i * 8 + 5] > 0.001f || docks.empty()) continue;
			size_t end = i;
			while (end + 3 < nV && sv[(end + 2) * 8 + 5] > sv[end * 8 + 5] &&
			       sv[end * 8 + 5] < 0.5f) end += 2;
			if (end == i || sv[end * 8 + 5] < 0.49f) continue;
			if (tryDocks(i,end,false) || candidates.empty() || !back || remove[i] || protectedRing.count(i)) { i=end-2; continue; }
			const size_t neck=candidates.front().neck;
			for (size_t j = i; j < neck; j += 2)
				widths[j] = widths[j+1] = BankSmooth(1.0f - float(neck-j) / 12.0f);
			for (size_t j = i; j <= end; j += 2) {
				const float fade = j <= neck ? 1.0f : 1.0f - BankSmooth(float(j-neck) / float(end-neck));
				influence[j] = influence[j+1] = fade;
			}
			i = end - 2;
		}
		// A source-facing dock meets the last pair of a stock strip.
		for (size_t i=2;i+1<nV && usedDocks.size()<docks.size();i+=2) {
			if (sv[8*i+5]<0.999f || sv[8*(i-2)+5]>=sv[8*i+5]) continue;
			tryDocks(i,i,true);
		}
	}
	// A late match must not inherit an earlier fallback's taper or Z lift.
	for(size_t ring:protectedRing) {
		widths[ring]=widths[ring+1]=1.f;
		influence[ring]=influence[ring+1]=0.f;
	}
	// Legacy single-edge forks reuse two indices. Multi-row forks are
	// stitched by the interval triangulator below. Resolve these edges
	// after stock stitching has established the canonical quad vertices.
	auto readId=[&](size_t slot) {
		uint32_t id;
		std::memcpy(&id,mesh.ib.data()+slot*4,4);
		return id;
	};
	auto samePoint=[&](size_t i,size_t j) {
		for (int c=0;c<3;++c)
			if (std::fabs(gv[8*i+c]-gv[8*j+c])>0.001f) return false;
		return true;
	};
	auto sameXY=[&](size_t i,size_t j) {
		return std::fabs(gv[8*i]-gv[8*j])<=0.001f &&
		       std::fabs(gv[8*i+1]-gv[8*j+1])<=0.001f;
	};
	for (size_t r=1;r<starts.size();++r) {
		const size_t end=starts[r];
		if (!joined.count(starts[r-1]) || end-starts[r-1]<12) continue;
		for (size_t q=6;q+6<starts[r-1];q+=6) {
			const bool left=samePoint(end-1,q+6) && samePoint(end-4,q);
			const bool right=samePoint(end-1,q+1) && samePoint(end-4,q+7);
			if (!left && !right) continue;
			const uint32_t l=readId(left?q+6:q+1), rr=readId(left?q:q+7);
			if (l>=base || rr>=base || readId(q+5)!=readId(q+6)) continue;
			std::memcpy(mesh.ib.data()+4*(end-1),&l,4);
			std::memcpy(mesh.ib.data()+4*(end-4),&rr,4);
			std::memcpy(mesh.ib.data()+4*(end-2),&rr,4);
			// Keep the inner tip opaque so the alpha mask cannot cut a slit.
			gv[8*(left?rr:l)+6]=0.5f;
			++counts.forks;
			break;
		}
	}
	// Triangulate the open bank interval against the inlet's last intact
	// cross section. Keep all trunk triangles and discard the old inlet tip.
	std::vector<std::pair<size_t,size_t>> cuts;
	std::vector<uint32_t> fans;
	std::set<uint32_t> cap;
	auto areaXY=[&](uint32_t a,uint32_t b,uint32_t c) {
		const float* x=gv+8*a; const float* y=gv+8*b; const float* z=gv+8*c;
		return (y[0]-x[0])*(z[1]-x[1])-(y[1]-x[1])*(z[0]-x[0]);
	};
	for (size_t r=1;r<starts.size();++r) {
		const size_t end=starts[r], begin=starts[r-1];
		if (end-begin<72 || !joined.count(begin)) continue;
		for (size_t q=6;q+6<begin;q+=6) {
			// On a sloping trunk, the patch uses the actual bank vertices
			// (including their Z), not the discarded inlet tip.
			const bool left=sameXY(end-4,q);
			if (!left && !sameXY(end-1,q+1)) continue;
			const size_t side=left?0:1;
			size_t hi=q+12;
			while (hi<begin && hi<=q+240 && !sameXY(left?end-1:end-4,hi+side)) hi+=6;
			if (hi>=begin || hi>q+240) continue;
			const auto boundary=std::upper_bound(starts.begin(),starts.end(),q);
			if (boundary==starts.end() || *boundary<=hi+6 || *(boundary-1)==q) continue;
			std::vector<uint32_t> rim;
			for (size_t j=q;j<=hi;j+=6) rim.push_back(readId(j+side));
			if (*std::max_element(rim.begin(),rim.end())>=base) continue;
			if (!left) std::reverse(rim.begin(),rim.end());
			const size_t cut=end-60;
			for (size_t tip=end-6;tip>=cut;tip-=6) {
				// Trace both curved sides and every intervening trunk vertex.
				std::vector<uint32_t> poly{readId(cut)};
				for (size_t j=cut;j<=tip;j+=6) poly.push_back(readId(j+1));
				poly.insert(poly.end(),rim.begin(),rim.end());
				for (size_t j=tip;j>cut;j-=6) poly.push_back(readId(j));
				if (*std::max_element(poly.begin(),poly.end())>=base) break;
				// Minimize the worst triangle over the whole inlet. A greedy
				// ear choice can leave one large closing fan or a sliver.
				// The boundary is ordered; a valid split must give positive
				// winding in both sub-polygons and the joining triangle.
				const size_t n=poly.size();
				const float invalid=1e30f;
				std::vector<float> cost(n*n,invalid);
				std::vector<size_t> split(n*n,n);
				auto length2=[&](uint32_t a,uint32_t b) {
					const float x=gv[8*a]-gv[8*b],y=gv[8*a+1]-gv[8*b+1];
					return x*x+y*y;
				};
				for (size_t i=1;i<n;++i) cost[(i-1)*n+i]=0;
				for (size_t span=2;span<n;++span) for (size_t i=0;i+span<n;++i) {
					const size_t j=i+span;
					for (size_t k=i+1;k<j;++k) {
						const float sub=(std::max)(cost[i*n+k],cost[k*n+j]);
						if (sub>=cost[i*n+j]) continue;
						const uint32_t a=poly[i],b=poly[k],c=poly[j];
						if (a<begin && b<begin && c<begin) continue;
						const float twice=areaXY(a,b,c);
						if (twice<=0.02f) continue;
						const float shape=(length2(a,b)+length2(b,c)+length2(c,a))/twice;
						const float score=(std::max)(sub,twice+0.45f*shape);
						if (score<cost[i*n+j]) {
							cost[i*n+j]=score;
							split[i*n+j]=k;
						}
					}
				}
				if (split[n-1]==n) continue;
				std::vector<uint32_t> patch;
				std::vector<std::pair<size_t,size_t>> work{{0,n-1}};
				while (!work.empty()) {
					const auto interval=work.back();
					work.pop_back();
					const size_t i=interval.first,j=interval.second,k=split[i*n+j];
					patch.insert(patch.end(),{poly[i],poly[k],poly[j]});
					if (k>i+1) work.emplace_back(i,k);
					if (j>k+1) work.emplace_back(k,j);
				}
				// Stems with no source dock still use independent triangles.
				// Canonicalize both sides, including the adjacent end quads.
				for (size_t j=q-6;j<=hi;j+=6) {
					const uint32_t ids[]={readId(j),readId(j+1),readId(j+7),
					                      readId(j),readId(j+7),readId(j+6)};
					std::memcpy(mesh.ib.data()+4*j,ids,sizeof(ids));
				}
				// The old centre-based ramp extended past the opening, leaving
				// opaque water on exposed edges. Measure from both curved banks
				// instead. Limit the fade to half the opening on narrow inlets.
				// Winding can swap the two ribbon slots. Read the opposite bank.
				const auto opposite=readId(q+1-side);
				const float outer=opposite<base && gv[8*opposite+6]<0.5f?1.f:0.f;
				const float fade=(std::min)(5.f,0.5f*std::sqrt(length2(rim.front(),rim.back())));
				auto bankDistance2=[&](uint32_t v,uint32_t a,uint32_t b) {
					const float dx=gv[8*b]-gv[8*a],dy=gv[8*b+1]-gv[8*a+1];
					const float x=gv[8*v]-gv[8*a],y=gv[8*v+1]-gv[8*a+1];
					const float t=(std::max)(0.f,(std::min)(1.f,(x*dx+y*dy)/(std::max)(0.00001f,dx*dx+dy*dy)));
					return (x-t*dx)*(x-t*dx)+(y-t*dy)*(y-t*dy);
				};
				for (auto v:rim) {
					float d2=fade*fade;
					for (size_t i=0;i<2;++i) {
						uint32_t prev=i?rim.front():rim.back();
						for (size_t j=tip;;j-=6) {
							const auto id=readId(j+i);
							d2=(std::min)(d2,bankDistance2(v,prev,id));
							prev=id;
							if (j==cut) break;
						}
					}
					gv[8*v+6]=outer+(0.5f-outer)*BankSmooth(std::sqrt(d2)/(std::max)(fade,0.001f));
				}
				// Where opposite atlas edges meet, interpolation crosses the
				// opaque centre. Route this short edge through the transparent cap.
				for (size_t i=0;i<2;++i) {
					const auto a=i?rim.front():rim.back(),b=readId(tip+i);
					if (std::fabs(gv[8*b+6]-outer)>0.5f) {
						cap.insert(a);
						cap.insert(b);
					}
				}
				// Restore only the contiguous exterior shoulder, stopping at
				// another opening or the unmodified bank.
				for (int dir:{-1,1}) {
					size_t j=dir<0?q:hi;
					for (int k=0;k<10;++k) {
						if (dir<0?j<=*(boundary-1):j+6>=*boundary) break;
						j=dir<0?j-6:j+6;
						const auto id=readId(j+side);
						if (id>=base) break;
						float& v=gv[8*id+6];
						if (v==outer || std::fabs(v-0.5f)<0.001f) break;
						v=outer;
						// Unwelded quads still have independent copies of the bank.
						const size_t start=*(boundary-1);
						for (size_t m=j>start?j-6:j;m<j+6;++m)
							if (samePoint(m,id)) gv[8*m+6]=outer;
					}
				}
				if (lift && ribbonStarts) {
					const auto trunkStart=*(boundary-1);
					const auto trunkPath=std::find(ribbonStarts->begin(),ribbonStarts->end(),trunkStart);
					const auto inletPath=std::find(ribbonStarts->begin(),ribbonStarts->end(),begin);
					if (trunkPath!=ribbonStarts->end() && inletPath!=ribbonStarts->end()) {
						RiverInletPatch opening{size_t(trunkPath-ribbonStarts->begin()),(q-trunkStart)/6,
						                        (hi-trunkStart)/6,side,size_t(inletPath-ribbonStarts->begin()),(cut-begin)/6,{}};
						for (size_t k=0;k<patch.size();k+=3) {
							std::array<std::array<float,3>,3> tri;
							for (size_t c=0;c<3;++c) std::copy_n(gv+8*patch[k+c],3,tri[c].begin());
							opening.triangles.push_back(tri);
						}
						lift->inletPatches.push_back(std::move(opening));
					}
				}
				cuts.push_back({cut,end});
				const auto mid=rim[rim.size()/2];
				const auto first=readId(cut),second=readId(cut+1);
				const float ax=0.5f*(gv[8*first]+gv[8*second])-gv[8*mid];
				const float ay=0.5f*(gv[8*first+1]+gv[8*second+1])-gv[8*mid+1];
				const float norm=(std::max)(0.001f,std::hypot(ax,ay));
				mesh.inlets.push_back({gv[8*mid],gv[8*mid+1],ax/norm,ay/norm,
				                       0.5f*std::sqrt(length2(first,second)),gv[8*mid+5]});
				++counts.patches;
				fans.insert(fans.end(),patch.begin(),patch.end());
				break;
			}
			break;
		}
	}
	if (!cuts.empty()) {
		size_t next=0;
		size_t src=0;
		for (auto cut:cuts) {
			std::memmove(mesh.ib.data()+4*next,mesh.ib.data()+4*src,4*(cut.first-src));
			next+=cut.first-src;
			src=cut.second;
		}
		std::memmove(mesh.ib.data()+4*next,mesh.ib.data()+4*src,4*(base-src));
		next+=base-src;
		mesh.ib.resize(4*(next+fans.size()));
		std::memcpy(mesh.ib.data()+4*next,fans.data(),4*fans.size());
	}
	// Isolate the transparent tip from long triangles crossing the trunk.
	// Split both incident faces at the same point, preserving XYZ and ripples.
	if (!cap.empty()) {
		std::map<std::pair<uint32_t,uint32_t>,uint32_t> splits;
		std::vector<std::array<float,8>> extra;
		std::vector<uint32_t> indices;
		auto splitEdge=[&](uint32_t a,uint32_t b) {
			auto& id=splits[{a,b}];
			if (id) return id;
			id=base+uint32_t(nV+extra.size());
			const float *x=gv+8*a,*y=gv+8*b;
			const float len=std::hypot(x[0]-y[0],x[1]-y[1]);
			const float t=1.0f/(1.5f+len);
			std::array<float,8> v{};
			for (int k=0;k<7;++k) v[k]=x[k]+t*(y[k]-x[k]);
			extra.push_back(v);
			return id;
		};
		for (size_t j=0;j<mesh.ib.size()/4;j+=3) {
			uint32_t a=readId(j),b=readId(j+1),c=readId(j+2);
			const int count=int(cap.count(a)+cap.count(b)+cap.count(c));
			if (!count || count==3 || a>=base || b>=base || c>=base) {
				indices.insert(indices.end(),{a,b,c});
				continue;
			}
			while (bool(cap.count(a))!=(count==1)) {
				const auto tmp=a; a=b; b=c; c=tmp;
			}
			const auto u=count==1?splitEdge(a,b):splitEdge(b,a);
			const auto v=count==1?splitEdge(a,c):splitEdge(c,a);
			indices.insert(indices.end(),{a,u,v,u,b,c,u,c,v});
		}
		for (auto id:cap) gv[8*id+5]=0.055f;
        // IDs below are the final ones after moving the stock block.
        for (const auto& e:splits)
            mesh.splitEdges.push_back({uint32_t(e.second-nV),e.first.first,e.first.second});
		if (lift) {
			lift->splitParents.resize(extra.size());
			for (const auto& e:splits) lift->splitParents[e.second-base-nV]=e.first;
		}
		// Insert the new vertices before the stock block used by the lift pass.
		for (auto& id:indices) if (id>=base)
			id=id<base+nV?id+uint32_t(extra.size()):id-uint32_t(nV);
		mesh.vb.resize((base+extra.size())*32);
		if (!extra.empty()) std::memcpy(mesh.vb.data()+32*base,extra.data(),32*extra.size());
		mesh.ib.resize(indices.size()*4);
		std::memcpy(mesh.ib.data(),indices.data(),mesh.ib.size());
	}
	const uint32_t baseVertex = static_cast<uint32_t>(mesh.vb.size() / 32);
	if (lift) { lift->base=baseVertex; lift->vertices=nV; lift->influence=influence; }
	std::vector<float> vbuf(nV * 8);
	for (size_t i = 0; i < nV; ++i) {
		float* o = vbuf.data() + i * 8;
		const float* in = sv + i * 8;
		std::memcpy(o, in, 32);
		if (!influence[i]) continue;
		if (widths[i] < 1.0f) {
			const float* other = sv + (i ^ 1) * 8;
			for (int k = 0; k < 3; ++k)
				o[k] += (other[k] - in[k]) * (0.5f * (1.0f - widths[i]));
		}
		if (o[5] < 0.5f) o[5] += influence[i] * (0.5f - o[5]);
		if (liftHeights) {
			const float gz = RiverGroundZ(g, o[0], o[1]) + 0.12f;
			if (gz > -1e20f && o[2] < gz) o[2] += influence[i] * (gz - o[2]);
		}
	}
	const uint8_t* vp = reinterpret_cast<const uint8_t*>(vbuf.data());
	mesh.vb.insert(mesh.vb.end(), vp, vp + vbuf.size() * 4);
	const bool idx16 = stock.indexFormat == 57;
	const size_t nidx = idx16 ? stock.ib.size() / 2 : stock.ib.size() / 4;
	mesh.ib.reserve(mesh.ib.size() + nidx * 4);
	for (size_t i=0; i+2<nidx; i+=3) {
		uint32_t tri[3]={};
		bool skip=false;
		for (size_t k=0;k<3;++k) {
			const size_t bytes=idx16 ? 2 : 4;
			std::memcpy(&tri[k],stock.ib.data()+(i+k)*bytes,bytes);
			if (tri[k]>=nV || remove[tri[k]]) skip=true;
			tri[k]+=baseVertex;
		}
		if (skip) continue;
		const auto* p=reinterpret_cast<const uint8_t*>(tri);
		mesh.ib.insert(mesh.ib.end(),p,p+sizeof(tri));
	}
	if (stats) *stats=counts;
	for (size_t i=0;i<docks.size();++i)
		if (!usedDocks.count(i)) RNote("Great River: unmatched dock %zu at (%.2f,%.2f)",i,docks[i].x,docks[i].y);
	RNote("Great River: docks=%zu front=%zu back=%zu stockTail=%zu flips=%zu forks=%zu patches=%zu",
	      docks.size(),counts.front,counts.back,counts.tails,counts.flips,counts.forks,counts.patches);
	for (auto& d : mesh.draws) d.indexCount = static_cast<uint32_t>(mesh.ib.size() / 4);
	return nV;
}

// Second stage of the split stock pipeline: raise only the stock vertices that
// carry a dock fade, using the final (post-carve) terrain. XY, indices and UV
// stay exactly as frozen by the planar stage and ClipWideJoins.
inline size_t LiftStockVertices(c5r::water::Mesh& mesh, const StockLift& lift,
                                const c5r::heightfield::HeightGrid& g)
{
	if (!lift.vertices || lift.influence.size()!=lift.vertices) return 0;
	const size_t total = mesh.vb.size() / 32;
	if (lift.base > total || lift.vertices > total - lift.base) return 0;
	float* vb = reinterpret_cast<float*>(mesh.vb.data());
	size_t lifted = 0;
	for (size_t i = 0; i < lift.vertices; ++i) {
		const float infl = lift.influence[i];
		if (infl <= 0.0f) continue;
		float* v = vb + 8 * (lift.base + i);
		const float gz = RiverGroundZ(g, v[0], v[1]) + 0.12f;
		if (gz > -1e20f && v[2] < gz) { v[2] += infl * (gz - v[2]); ++lifted; }
	}
	return lifted;
}

// Offline development snapshot: writes the real map inputs the local weld and
// mouth work need next to server.exe:
//   river-snapshot-latest.json   grid meta + every generated path section
//                                (main stems and connectors; thin rivers come from
//                                the separate stock-river dump next to it)
//   river-snapshot-latest.bin    terrain heights (uint16, every 2nd sample)
//   river-snapshot-latest.mesh   final buffers passed to setGreatRiverMesh
// The mesh tag distinguishes successive edits within one field load.
inline bool WriteFinalRiverMesh(uint32_t tag, const c5r::water::Mesh& finalMesh)
{
	const auto& mesh=finalMesh;
	wchar_t exePath[MAX_PATH] = {};
	const DWORD en = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	if (en == 0 || en >= MAX_PATH) return false;
	std::wstring dir(exePath, en);
	const size_t slash = dir.find_last_of(L"\\/");
	if (slash == std::wstring::npos) return false;
	dir.resize(slash);
	FILE* raw = nullptr;
	if (_wfopen_s(&raw, (dir + L"\\river-snapshot-latest.mesh").c_str(), L"wb") || !raw) return false;
	const uint32_t header[] = {tag, uint32_t(mesh.vb.size()), uint32_t(mesh.ib.size())};
	const bool ok = fwrite(header, sizeof(header), 1, raw) == 1 &&
	    fwrite(mesh.vb.data(), 1, mesh.vb.size(), raw) == mesh.vb.size() &&
	    fwrite(mesh.ib.data(), 1, mesh.ib.size(), raw) == mesh.ib.size();
	if (fclose(raw) || !ok) return false;
	return true;
}

// Shared row-major, every-other-sample format. Close both outputs on write errors.
inline bool WriteRiverRows(const c5r::heightfield::HeightGrid& g, FILE* hf, FILE* mf)
{
    const size_t width = (size_t(g.samplesX)+1)/2;
    std::vector<uint16_t> heights(width);
    std::vector<uint8_t> materials(mf ? width : 0);
    bool ok=true;
    for (uint32_t r=0; ok && r<g.samplesY; r+=2) {
        for (uint32_t c=0; c<g.samplesX; c+=2) {
            const size_t idx=g.index(c,r);
            heights[c/2]=g.h[idx];
            if (mf) materials[c/2]=g.mat[idx];
        }
        ok=fwrite(heights.data(),sizeof(uint16_t),width,hf)==width;
        if (mf && fwrite(materials.data(),1,width,mf)!=width) ok=false;
    }
    if (mf && fclose(mf)) ok=false;
    if (fclose(hf)) ok=false;
    return ok;
}

// Development surface snapshots next to the exe: post-carve heights and
// materials at the same every-2nd-sample layout as river-snapshot-latest.bin.
// Used to attribute green residue / bank material differences without guessing.
inline bool WriteFinalRiverSurface(const c5r::heightfield::HeightGrid& g)
{
	if (g.h.empty() || !g.samplesX || !g.samplesY) return false;
	wchar_t exePath[MAX_PATH] = {};
	const DWORD en = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
	if (en == 0 || en >= MAX_PATH) return false;
	std::wstring dir(exePath, en);
	const size_t slash = dir.find_last_of(L"\\/");
	if (slash == std::wstring::npos) return false;
	dir.resize(slash);
	const bool haveMat = g.mat.size() == g.h.size();
	FILE* hf = nullptr;
	FILE* mf = nullptr;
	if (_wfopen_s(&hf, (dir + L"\\river-snapshot-latest.post.bin").c_str(), L"wb") != 0 || !hf) return false;
	if (haveMat && (_wfopen_s(&mf, (dir + L"\\river-snapshot-latest.post.mat").c_str(), L"wb") != 0 || !mf)) { fclose(hf); return false; }
	return WriteRiverRows(g,hf,mf);
}

// Cache one ship origin per Great River plot from the FINAL triangles.
// A point near the middle of a ribbon diagonal stays inside both banks.
// Narrow terminal corners can only accommodate a point nearer the bank.
inline void BuildShipAnchors(const SrvFeed::PlotRecord* recs,size_t n,uint32_t w,
                             c5r::heightfield::HeightGrid& g,const c5r::water::Mesh& mesh,
                             size_t generatedVertices,const RiverPlan& plan)
{
	g.riverAnchors.clear();
	g.riverCorridors.clear();
	if (!w || !generatedVertices || generatedVertices>mesh.vb.size()/32 || mesh.stride!=32 || mesh.ib.size()%12) return;
	const float period=g.wrapX?c5r::arc::worldWidth(g):0.f;
	struct Site { size_t tile; float x,y; };
	std::map<std::pair<int,int>,std::vector<Site>> bins;
	auto bin=[](float x){ return int(std::floor(x/64.f)); };
	for (size_t i=0;i<n;++i) if (IsGreatRiver(recs[i])) {
		float p[2];
		c5r::arc::plotToWorldXY(g,int(i%w),int(i/w),p);
		for (int k=period?-1:0;k<=(period?1:0);++k) {
			float x=p[0]+k*period;
			for (int u=bin(x-37);u<=bin(x+37);++u)
				for (int v=bin(p[1]-37);v<=bin(p[1]+37);++v)
					bins[{u,v}].push_back({i,x,p[1]});
		}
	}
	if (bins.empty()) return;
	// Main-river sections near the anchors: the smooth pre-bank-shift stem
	// gives the ship's heading and the moving-ship corridor, while the section
	// centre and width describe where the water actually is. The yaw is the
	// placement convention (front along local -y, yaw = heading + 90 deg),
	// matching ShipsMoored's MooredSlot. Using the stem avoids the bank-width
	// wave (about 2 world units, 40-unit wavelength): following the mesh
	// midpoints made a straight reach look like a zigzag.
	struct ShipSite { float x, y, yaw, width; };
	std::vector<ShipSite> sites;
	for (size_t pi=0; pi<plan.sections.size() && pi<plan.paths.size(); ++pi) {
		if (plan.paths[pi].waterPriority != 0) continue;
		const auto& secs = plan.sections[pi];
		const bool haveStem = pi < plan.stemPoints.size() && plan.stemPoints[pi].size() == secs.size();
		const auto& stem = haveStem ? plan.stemPoints[pi] : plan.paths[pi].pts;
		std::vector<c5r::heightfield::HeightGrid::RiverCorridorPoint> corridor;
		float along = 0.0f;
		for (size_t k=0; k<secs.size(); ++k) {
			const BankSection& s = secs[k];
			float yaw = std::atan2(-s.normal.x, s.normal.y) + 1.5707963267948966f;
			if (k < stem.size()) {
				const size_t a = k > 0 ? k - 1 : k;
				const size_t b = k + 1 < stem.size() ? k + 1 : k;
				const float tx = stem[b].x - stem[a].x, ty = stem[b].y - stem[a].y;
				if (tx * tx + ty * ty > 1e-12f) yaw = std::atan2(ty, tx) + 1.5707963267948966f;
			}
			const float width = s.leftHalf() + s.rightHalf();
			sites.push_back({s.centre.x, s.centre.y, yaw, width});
			if (k < stem.size()) {
				if (k > 0) along += std::hypot(stem[k].x - stem[k - 1].x, stem[k].y - stem[k - 1].y);
				corridor.push_back({stem[k].x, stem[k].y, s.surfaceZ, yaw, width, along});
			}
		}
		if (corridor.size() >= 2) g.riverCorridors.push_back(std::move(corridor));
	}
	g.riverAnchors.resize(n);
	std::vector<float> best(n,1e9f);
	const float* vb=reinterpret_cast<const float*>(mesh.vb.data());
	for (size_t i=0;i<mesh.ib.size();i+=12) {
		uint32_t id[3]; memcpy(id,mesh.ib.data()+i,12);
		if (id[0]>=generatedVertices || id[1]>=generatedVertices || id[2]>=generatedVertices) continue;
		const float* v[3]={vb+8*id[0],vb+8*id[1],vb+8*id[2]};
		int edge=0;
		float length2=0;
		for (int j=0;j<3;++j) {
			float x=v[j][0]-v[(j+1)%3][0], y=v[j][1]-v[(j+1)%3][1];
			if (x*x+y*y>length2) { edge=j; length2=x*x+y*y; }
		}
		const auto a=v[edge], b=v[(edge+1)%3], c=v[(edge+2)%3];
		if (length2<1 || length2>1600 || std::fabs((b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]))<1e-5f) continue;
		for (float t:{.46f,.24f,.68f,.12f,.80f}) {
			float p[3];
			for (int j=0;j<3;++j) p[j]=t*a[j]+(.92f-t)*b[j]+.08f*c[j];
			auto it=bins.find({bin(p[0]),bin(p[1])});
			if (it==bins.end()) continue;
			for (const Site& s:it->second) {
				float x=p[0]-s.x,y=p[1]-s.y;
				if (std::fabs(x)>31.9f || .5f*std::fabs(x)+.8660254f*std::fabs(y)>31.9f) continue;
				float score=x*x+y*y+1500.f*std::fabs(t-.46f);
				if (score>=best[s.tile]) continue;
				best[s.tile]=score;
				float yaw=0.f, waterWidth=0.f;
				float nearest=1e30f;
				for (const ShipSite& site : sites) {
					const float sx=p[0]-site.x, sy=p[1]-site.y;
					const float d2=sx*sx+sy*sy;
					if (d2<nearest) { nearest=d2; yaw=site.yaw; waterWidth=site.width; }
				}
				g.riverAnchors[s.tile]={x,y,p[2],yaw,waterWidth,true};
			}
		}
	}
}

inline bool WriteRiverSnapshot(const RiverPlan& plan, const SrvFeed::PlotRecord* recs, size_t n,
                               uint32_t w, uint32_t h, const c5r::heightfield::HeightGrid& g,
                               uint32_t tag, const c5r::water::Mesh* finalMesh = nullptr, uint32_t meshTag = 0)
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
	if (!meshTag) meshTag=tag;
	if (finalMesh && !WriteFinalRiverMesh(meshTag,*finalMesh)) return false;
	const uint32_t st = 2;
	FILE *hf=nullptr, *mf=nullptr;
	if (_wfopen_s(&hf,bpath.c_str(),L"wb") || !hf) return false;
	if (g.mat.size()==g.h.size() && (_wfopen_s(&mf,(dir+L"\\river-snapshot-latest.mat").c_str(),L"wb") || !mf)) {
		fclose(hf);
		return false;
	}
	if (!WriteRiverRows(g,hf,mf)) return false;
	const auto& paths = plan.paths;
	FILE* f = nullptr;
	if (_wfopen_s(&f, jpath.c_str(), L"wb") != 0 || !f) return false;
	fprintf(f, "{\n\"tag\":%u,\"stride\":%u,\"mapW\":%u,\"mapH\":%u,\"samplesX\":%u,\"samplesY\":%u,",
	        tag, st, w, h, g.samplesX, g.samplesY);
	fprintf(f, "\"meshTag\":%u,",meshTag);
	fprintf(f, "\"worldWidth\":%.9g,\"meshStage\":\"final\",\"terrainStage\":\"preCarve\",\"materialStage\":\"preCarve\",\"planStage\":\"frozenPreCarve\",",c5r::arc::worldWidth(g));
	fprintf(f, "\"sx\":%.6f,\"sy\":%.6f,\"sz\":%.6f,\"ox\":%.6f,\"oy\":%.6f,\"waterZ\":%.6f,\"wrapX\":%d,\"terrainBytes\":%zu,\n\"paths\":[\n",
	        g.sx, g.sy, g.sz, g.ox, g.oy, g.waterZ, (int)g.wrapX, g.h.size() * 2);
	for (size_t pi = 0; pi < paths.size(); ++pi) {
		const RiverPath& rp = paths[pi];
		if (pi >= plan.sections.size()) break;
		const auto& sec = plan.sections[pi];
		fprintf(f, "{\"prio\":%d,\"bank\":%d,\"pts\":[", rp.waterPriority, (int)rp.bankDecal);
		for (size_t k = 0; k < sec.size(); ++k)
			fprintf(f, "%s[%.3f,%.3f,%.4f,%.4f,%.4f,%.4f,%.5f,%.5f,%.4f,%.4f]", k ? "," : "", sec[k].centre.x, sec[k].centre.y,
			        sec[k].scale, sec[k].surfaceZ, sec[k].leftFactor, sec[k].rightFactor,
			        sec[k].normal.x, sec[k].normal.y, sec[k].leftHalf(), sec[k].rightHalf());
		fprintf(f, "]}%s\n", pi + 1 < paths.size() ? "," : "");
	}
	fprintf(f, "],\"plots\":[");
	bool first = true;
	for (size_t i = 0; i < n; ++i) {
		const auto& r = recs[i];
		const bool river = IsGreatRiver(r);
		if (!river && !r.riverEdges && r.plotType != 3) continue;
		float xy[2];
		c5r::arc::plotToWorldXY(g, int(i%w), int(i/w), xy);
		fprintf(f,"%s[%zu,%zu,%d,%d,%d,%.3f,%.3f]", first?"":",", i%w,i/w,int(river),int(r.riverEdges),int(r.plotType),xy[0],xy[1]);
		first = false;
	}
	fprintf(f, "],\"bankTerrain\":[");
	for (size_t i=0;i<n;++i)
		fprintf(f,"%s[%d,%d,%d]",i?",":"",int(recs[i].terrain),int(recs[i].plotType),int(recs[i].known));
	fprintf(f, "]}\n");
	fclose(f);
	return true;
}

// Compatibility entry point for callers without a shared plan.
inline bool WriteRiverSnapshot(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                               const c5r::heightfield::HeightGrid& g, uint32_t tag,
                               const c5r::water::Mesh* finalMesh = nullptr, uint32_t meshTag = 0)
{
	RiverPlan plan;
	BuildRiverPlan(recs, n, w, h, g, plan, false);
	return WriteRiverSnapshot(plan, recs, n, w, h, g, tag, finalMesh, meshTag);
}

// Carve underneath the same cross sections as the ribbon. The submerged bed
// is shallow; the visible shoulder rises from the ribbon edge to the original
// terrain at the outer radius.
// R4.4 diagnostics: optional per-stage copies of the carved field. Only the
// offline lab passes this; the runtime keeps nullptr and pays nothing.
struct CarveStages {
	std::vector<uint16_t> restoredH, passAH;
	std::vector<uint8_t> restoredMat, passAMat;
};

inline bool CarveChannel(const RiverPlan& plan, const SrvFeed::PlotRecord* recs, size_t n,
                         uint32_t w, uint32_t h, c5r::heightfield::HeightGrid& g,
                         const std::vector<int>* mainStarts = nullptr,
                         std::unordered_map<size_t,uint32_t>* original = nullptr,
                         CarveStages* stages = nullptr, uint8_t shoreMat = 255, const uint8_t* bankRows = nullptr)
{
	if (!recs || w == 0 || h == 0 || n != static_cast<size_t>(w) * h || g.h.empty() ||
	    g.samplesX == 0 || g.samplesY == 0 || g.sx <= 0.0f || g.sy <= 0.0f || g.sz <= 0.0f)
		return false;
	// The channel is cut into the Great River plots only. A chain that bends
	// around a foreign tile (a forest, a hill, a non-feature plot) used to sink
	// that tile's ground under its river, leaving a teal pond where the sea
	// plane showed through the lowered forest floor.
	const std::vector<GreatHex> cells = BuildGreatHexes(recs, w, h, g, false);
	// TerrainTypes per Great River cell (row-major, same order as cells), used
	// by the Stage-2B outer bank slope to vary steepness by biome.
	std::vector<int8_t> terrains(cells.size(), -1);
	std::vector<uint8_t> rockyCells(cells.size(),0);
	{
		size_t ord = 0;
		for (uint32_t ty = 0; ty < h; ++ty)
			for (uint32_t tx = 0; tx < w; ++tx) {
				if (!IsGreatRiver(recs[static_cast<size_t>(ty) * w + tx])) continue;
				const auto plot=recs[static_cast<size_t>(ty)*w+tx].plotType;
				rockyCells[ord]=plot==0 || plot==1;
				terrains[ord++] = recs[static_cast<size_t>(ty) * w + tx].terrain;
			}
	}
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
	const auto& paths = plan.paths;
	if (paths.empty() || plan.sections.size() != paths.size()) return false;

	struct Seg {
		BankSection a, b;
		bool mouth;
		std::array<float,2> outerA{15.f,15.f}, outerB{15.f,15.f};
		std::array<float,2> beachA{}, beachB{};
	};
	std::set<size_t> receivers;
	for (const auto& path : paths) {
		if (path.frontWater) receivers.insert(path.frontReceiver);
		if (path.backWater) receivers.insert(path.backReceiver);
	}
	const auto wetCells = BuildGreatHexes(recs, w, h, g, false, &receivers);
	std::vector<Seg> segs;
	int mainIdx = 0;
	for (size_t pi = 0; pi < paths.size(); ++pi) {
		const RiverPath& rp = paths[pi];
		// Include connectors in the bed, without consuming a main weld offset.
		if (rp.waterPriority > 2) continue;
		const std::vector<BankSection>& sections = plan.sections[pi];
		int start = 0;
		if (rp.waterPriority <= 1 && mainStarts && mainIdx < static_cast<int>(mainStarts->size())) {
			start = (std::max)(0, (std::min)((*mainStarts)[mainIdx], static_cast<int>(sections.size()) - 1));
		}
		if (rp.waterPriority <= 1) ++mainIdx;
		// Approximate dry end caps with a short taper. Never extend into
		// the receiving lake/sea or beyond a clipped welded inlet.
		auto cap=[&](BankSection edge,float sign) {
			BankSection tip=edge;
			tip.centre.x+=sign*edge.normal.y*5;
			tip.centre.y-=sign*edge.normal.x*5;
			tip.scale*=0.18f;
			if (sign<0) segs.push_back({tip,edge,false});
			else segs.push_back({edge,tip,false});
		};
		if (sections.size()>1 && rp.waterPriority==0) {
			if (!start && !rp.frontWater) cap(sections.front(),-1);
			if (!rp.backWater && !rp.joinsStem) cap(sections.back(),1);
		}
		const size_t end=sections.size();
		auto outer=[&](size_t i) {
			const float bend=(std::max)(-1.f,(std::min)(1.f,sections[i].bend));
			float factor=1.f;
			const GreatHex* cell=ContainingGreatTile(cells,sections[i].centre.x,sections[i].centre.y);
			if (cell) {
				const int local=int(cell-cells.data());
				if (local>=0 && local<int(terrains.size())) factor=TerrainBankFactor(terrains[local]);
			}
			// A wide reservoir should not excavate another full river width into the next tile.
            auto reach=[&](float half){
                float bank=kBankReachMin+kBankReachScale*half;
                return (bank-sections[i].pool*(std::max)(0.f,bank-12.f))*factor;
            };
            const float baseL=reach(sections[i].leftHalf());
			const float baseR=reach(sections[i].rightHalf());
			return std::array<float,2>{baseL*(1.f+kBankBendSlope*bend),
			                           baseR*(1.f-kBankBendSlope*bend)};
		};
		for (size_t i = static_cast<size_t>(start); i + 1 < end; ++i) {
			const P2& a = sections[i].centre;
			const P2& b = sections[i + 1].centre;
			const bool mouth = (rp.frontWater && std::hypot(a.x - sections.front().centre.x, a.y - sections.front().centre.y) < kMouthFlareLen) ||
			                   (rp.backWater && std::hypot(b.x - sections.back().centre.x, b.y - sections.back().centre.y) < kMouthFlareLen);
			segs.push_back({sections[i], sections[i + 1], mouth,outer(i),outer(i+1)});
			if (shoreMat == 255 || rp.waterPriority > 1 || mouth) continue;
			auto beach = [&](size_t j, int side) {
				const auto& s = sections[j];
				const auto* cell = ContainingGreatTile(cells,s.centre.x,s.centre.y);
				if (!cell) return 0.f;
				const int biome = terrains[cell-cells.data()];
				const float base = biome==2 ? 3.6f : biome==1 ? 2.4f : biome==0 ? 1.8f : 1.1f;
				float open = 0.f;
				if (pi<plan.junctionBanks.size() && j<plan.junctionBanks[pi].size())
					open = plan.junctionBanks[pi][j][side];
				if (pi<plan.openingBanks.size() && j<plan.openingBanks[pi].size())
					open = (std::max)(open,plan.openingBanks[pi][j][side]);
				const float bend = (std::max)(-1.f,(std::min)(1.f,side ? -s.bend : s.bend));
				const float shelf=1.f+s.pool*(.42f+.36f*std::sin(.29f*s.along+side*3.f));
                return base*shelf*(1.f+.7f*bend)*(1.f-open);
			};
			for (int side=0;side<2;++side) {
				segs.back().beachA[side]=beach(i,side);
				segs.back().beachB[side]=beach(i+1,side);
			}
		}
	}
	if (segs.empty()) return false;
	// The loop also fills the old thin-river trough (below the sea plane) inside the
	// Great River plots: it reaches wider than the bank slope.
	static const float kTroughFillBand = 60.0f;
	bool changed = false;
	// ---- Repair the old EXE thin-river valley inside the Great River plots ----
	// The map's terrain was generated with a thin river there: its valley/painted
	// flood-plain material (green patches) and shallow carve stay behind after the
	// thin river is replaced by the Great River. Inside every Great River hex, away
	// from our own bank slope, restore the samples to the tile's normal ground
	// material and height (taken from the parts of the tile far from the river).
	std::vector<const Seg*> localSegments;
	auto distToRiver = [&](float px, float py, bool& mouth) {
		float dmin2 = 1e30f;
		for (const Seg* candidate : localSegments) {
			const Seg& sg=*candidate;
			const P2& a = sg.a.centre; const P2& b = sg.b.centre;
			const float dx = b.x - a.x, dy = b.y - a.y;
			const float dd = dx * dx + dy * dy;
			float t = dd > 1e-9f ? ((px - a.x) * dx + (py - a.y) * dy) / dd : 0.0f;
			t = (std::min)(1.0f, (std::max)(0.0f, t));
			const float ex = a.x + t * dx - px, ey = a.y + t * dy - py;
			const float d2 = ex * ex + ey * ey;
			if (d2 < dmin2) { dmin2 = d2; mouth=sg.mouth; }
		}
		return std::sqrt(dmin2);
	};
	const bool haveMat = g.mat.size() == g.h.size();
	auto remember=[&](size_t idx) {
		if (original) original->emplace(idx,uint32_t(g.h[idx]) | (haveMat ? uint32_t(g.mat[idx])<<16 : 0u));
	};
	// BuildGreatHexes emits the same row-major great plots. Each
	// histogram and restore is confined to the disjoint inner footprint
	// (25.5 units on each axis vs 64 x 55.4 centre spacing).
	std::vector<int> materials(cells.size(),-1);
	size_t ordinal=0;
	for (uint32_t ty = 0; ty < h; ++ty) {
		for (uint32_t tx = 0; tx < w; ++tx) {
			if (!IsGreatRiver(recs[static_cast<size_t>(ty) * w + tx])) continue;
			const size_t cellIndex=ordinal++;
			const std::vector<GreatHex> oneCell{cells[cellIndex]};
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
			uint32_t matAtValley[256] = {};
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
						const uint16_t hb = g.h[idx] >> 8;
						if (hb == normalByte) {
							++matAtNormal[g.mat[idx]];
							++matAtNormalN;
						} else if (hb < normalByte) {
							// Materials that occur in the old valley are the
							// flood-plain / old thin-river paint.  The same
							// material can survive at the normal plateau height
							// (the old pass only cleaned samples below
							// normalByte); remember it for the material-only
							// cleanup without touching unrelated ground.
							++matAtValley[g.mat[idx]];
						}
					}
				}
			}
			uint8_t normalMat = 0; uint32_t bestM = 0;
			if (matAtNormalN > 0) {
				for (int k = 0; k < 256; ++k) if (matAtNormal[k] > bestM) { bestM = matAtNormal[k]; normalMat = static_cast<uint8_t>(k); }
			} else {
				for (int k = 0; k < 256; ++k) if (matHist[k] > bestM) { bestM = matHist[k]; normalMat = static_cast<uint8_t>(k); }
			}
			struct DockSample { float x,y,core,radius; };
			std::vector<DockSample> nearby;
			for (const auto& path : paths) {
				if (path.waterPriority != 2) continue;
				for (size_t k = 0; k < path.pts.size(); ++k) {
					P2 q = path.pts[k];
					const float half = kRibbonHalfWidth * path.scale[k];
					const float radius = half + 3.0f;
					if (g.wrapX) {
						const float period = g.samplesX * g.sx;
						q.x -= period * std::round((q.x-tcx)/period);
					}
					if (std::fabs(q.x-tcx) <= R+radius && std::fabs(q.y-tcy) <= R+radius)
						nearby.push_back({q.x,q.y,(std::max)(2.0f, half*0.7f),radius});
				}
			}
			if (haveMat) materials[cellIndex]=normalMat;
			// Reject only segments whose bounds cannot reach this tile.
			localSegments.clear();
			const float reach=R+kTroughFillBand+12.f;
			for (const Seg& seg:segs) {
				const P2 a=seg.a.centre,b=seg.b.centre;
				if ((std::max)(a.x,b.x)<tcx-reach || (std::min)(a.x,b.x)>tcx+reach ||
				    (std::max)(a.y,b.y)<tcy-reach || (std::min)(a.y,b.y)>tcy+reach) continue;
				localSegments.push_back(&seg);
			}
			// 2. restore the old valley away from our own bank slope
			for (int r = tr0; r <= tr1; ++r) {
				const float py = r * g.sy - g.oy;
				for (int c = tc0; c <= tc1; ++c) {
					const float px = c * g.sx - g.ox;
					const float ddx = (px - tcx) / 34.0f, ddy = (py - tcy) / 34.0f;
					const float ax = std::fabs(ddx), ay = std::fabs(ddy);
					// Restore the whole Great River hex, not only the inner
					// histogram footprint: old paint at the hex rim survived
					// the inner-only pass (visible as green patches near the
					// tile edge).  The hexes have disjoint interiors, so each
					// sample is still owned by exactly one tile.
					if (!InGreatTile(oneCell, px, py)) continue;
					const size_t idx = static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c);
					uint16_t& hv = g.h[idx];
					const bool below = (hv >> 8) < normalByte;
					const bool inside = InGreatTile(cells,px,py);
					const bool wet = InGreatTile(wetCells,px,py);
					if (!below) {
						// Flood-plain / old thin-river paint at the normal plateau
						// height: remove it only when the material also occurs in
						// this tile's old valley.  Legitimate higher-ground
						// material variation is left alone.
						if ((hv >> 8) != normalByte || !haveMat || !inside || wet || g.mat[idx]==normalMat ||
						    matAtValley[g.mat[idx]] < 8) continue;
						bool mouth=false;
						if (distToRiver(px, py, mouth) > kTroughFillBand + 12.0f) continue;
						remember(idx);
						g.mat[idx] = normalMat;
						changed = true;
						continue;
					}
					bool mouth=false;
					const float d = distToRiver(px, py, mouth);
					if (d > kTroughFillBand + 12.0f) continue;
					// Restore inland depressions before both raster passes. Never
					// raise the receiving shore or the bed of a real mouth.
					const bool submerged=(hv >> 8)*g.sz < g.waterZ+0.3f;
					if (submerged && (mouth || !inside || wet)) continue;
					remember(idx);
					bool ch = false;
					// The old thin river painted this tile's valley (flood plain material). Restore the
					// ground material everywhere in the tile, including beside/under our own ribbon: the
					// carve below then shapes the native channel, so the green paint must not survive.
					if (haveMat && g.mat[idx] != normalMat) { g.mat[idx] = normalMat; ch = true; }
					// Restore the old valley before cutting the new bed.
					// A connector follows the original valley. Keep its core open
					// and feather the restored height into the surrounding bank.
					// Avoid a raised plateau at the old rectangular restoration boundary.
					const float edge = (std::max)((std::max)(ax,ay)/0.75f, (ax+ay*0.577f)/0.85f);
					float fill = BankSmooth((1.0f-edge)*(submerged?5.f:3.f));
					for (const auto& q : nearby) {
						const float dx = px-q.x, dy = py-q.y;
						if (std::fabs(dx) > q.radius || std::fabs(dy) > q.radius) continue;
						fill = (std::min)(fill, BankSmooth((std::hypot(dx,dy)-q.core)/(q.radius-q.core)));
					}
					if (hv < normalH && fill > 0) {
						hv += static_cast<uint16_t>((normalH-hv)*fill + 0.5f);
						ch = true;
					}
					if (ch) changed = true;
				}
			}
		}
	}
	// Native river paint straddles the original edge. Restore the other
	// bank from its own dry interior, never from the Great River biome.
	// Slot 37 is the legacy valley paint in the SP terrain palette.
	if (haveMat) {
		constexpr uint8_t valley = 37;
		static const int dq[] = {1,1,0,-1,-1,0}, dr[] = {0,-1,-1,0,1,1};
		size_t cleaned = 0;
		for (int y=0; y<int(h); ++y) for (int x=0; x<int(w); ++x) {
			const auto& tile=recs[size_t(y)*w+x];
			if (IsGreatRiver(tile) || tile.plotType==3 || tile.plotType==0) continue;
			unsigned replaced=0, live=0;
			for (int d=0; d<6; ++d) {
				const int ny=y+dr[d];
				if (ny<0 || ny>=int(h)) continue;
				int nx=x-(y>>1)+dq[d]+(ny>>1);
				if (g.wrapX) nx=(nx+int(w))%int(w);
				if (nx<0 || nx>=int(w)) continue;
				const auto& other=recs[size_t(ny)*w+nx];
				const auto& owner=d<3 ? tile : other;
				if (IsGreatRiver(other)) replaced|=1u<<d;
				else if (other.plotType==3 || !(owner.known & SrvFeed::kPlotKnownRiverEdges) ||
				         (owner.riverEdges & (1u<<(d%3)))) live|=1u<<d;
			}
			if (!replaced) continue;
			float center[2];
			c5r::arc::plotToWorldXY(g,x,y,center);
			int hist[256]={};
			std::vector<size_t> stains;
			std::unordered_map<size_t,bool> remaining;
			const int cx=int(std::lround((center[0]+g.ox)/g.sx));
			const int cy=int(std::lround((center[1]+g.oy)/g.sy));
			const int rx=int(std::ceil(32/g.sx)), ry=int(std::ceil(37/g.sy));
			for (int r=(std::max)(0,cy-ry); r<=cy+ry && r<int(g.samplesY); ++r)
			for (int c=(std::max)(0,cx-rx); c<=cx+rx && c<int(g.samplesX); ++c) {
				const float dx=c*g.sx-g.ox-center[0], dy=r*g.sy-g.oy-center[1];
				const float a=dx*.5f-dy*.8660254f, b=-dx*.5f-dy*.8660254f;
				const float side[]={dx,a,b,-dx,-a,-b};
				const float extent=(std::max)(std::fabs(dx),(std::max)(std::fabs(a),std::fabs(b)));
				if (extent>32.f) continue;
				const size_t idx=size_t(r)*g.samplesX+c;
				if (g.h[idx]*g.sz/255.f<=g.waterZ+.3f) continue;
				if (g.mat[idx]!=valley) {
					if (extent<18.f) ++hist[g.mat[idx]];
					continue;
				}
				bool nearOld=false, protect=false;
				for (int d=0; d<6; ++d) {
					if ((replaced & (1u<<d)) && side[d]>6.f) nearOld=true;
					if ((live & (1u<<d)) && side[d]>18.f) protect=true;
				}
				if (protect) continue;
				if (nearOld) stains.push_back(idx);
				else remaining.emplace(idx,true);
			}
			const int mat=int(std::max_element(hist,hist+256)-hist);
			if (hist[mat]<16) continue;
			// A wide endcap can extend through the neighbour's centre.
			// Follow only connected paint, stopping at protected banks.
			for (size_t k=0; k<stains.size() && !remaining.empty(); ++k) {
				const size_t i=stains[k];
				const size_t around[]={i-1,i+1,i-g.samplesX,i+g.samplesX};
				for (size_t j : around)
					if (remaining.erase(j)) stains.push_back(j);
			}
			for (size_t idx : stains) {
				remember(idx);
				g.mat[idx]=uint8_t(mat);
				++cleaned;
				changed=true;
				// Leave elevations to the two profile passes. An abrupt
				// fill at a material boundary creates an artificial ridge.
			}
		}
		if (cleaned) RNote("Great River: restored %zu adjacent valley samples",cleaned);
	}
	if (stages) {
		stages->restoredH = g.h;
		if (haveMat) stages->restoredMat = g.mat;
	}
	// List A establishes the profile once per covered sample. List B uses
	// that completed surface, including at overlaps between different paths.
	struct Vertex { float x,y,z,across,weight,bend; float beach=0.f, distance=0.f; };
	struct Sample { uint16_t original, target; bool core; bool submerged=false; uint8_t bank=255; float nearest=1e6f; };
	std::unordered_map<size_t,Sample> touched;
	const float units=255.0f/g.sz;
	auto packed=[](float v) {return uint16_t((std::max)(0.f,(std::min)(65535.f,v)));};
	auto vertex=[&](const BankSection& s,int side,bool outer=false,float reach=0.f) {
		float offset=side>0?s.leftHalf():side<0?-s.rightHalf():0;
		if (outer) offset+=side*reach;
		return Vertex{(s.centre.x+offset*s.normal.x+g.ox)/g.sx,
		              (s.centre.y+offset*s.normal.y+g.oy)/g.sy,
		              s.surfaceZ*units,float(side),outer?0.f:1.f,s.bend};
	};
	for (int pass=0;pass<2;++pass) {
			auto triangle=[&](Vertex a,Vertex b,Vertex c,bool dilate,bool mouth) {
				const float bx=b.x-a.x,by=b.y-a.y,cx=c.x-a.x,cy=c.y-a.y;
				const float det=bx*cy-by*cx;
				if (std::fabs(det)<1e-6f) return;
				const int xm=dilate?int(std::ceil(kCarveDilate/g.sx)):0;
				const int ym=dilate?int(std::ceil(kCarveDilate/g.sy)):0;
				int x0=int(std::ceil((std::min)({a.x,b.x,c.x})))-xm;
				int x1=int(std::floor((std::max)({a.x,b.x,c.x})))+xm;
				int y0=(std::max)(0,int(std::ceil((std::min)({a.y,b.y,c.y})))-ym);
				int y1=(std::min)(int(g.samplesY)-1,int(std::floor((std::max)({a.y,b.y,c.y})))+ym);
				if (x1-x0>int(g.samplesX)/2) return;
				const float dil2=kCarveDilate*kCarveDilate;
				const float awx=a.x*g.sx, awy=a.y*g.sy;
				const float bxw=b.x*g.sx-awx, byw=b.y*g.sy-awy;
				const float cxw=c.x*g.sx-awx, cyw=c.y*g.sy-awy;
				const float minwx=(std::min)(0.f,(std::min)(bxw,cxw)), maxwx=(std::max)(0.f,(std::max)(bxw,cxw));
				const float minwy=(std::min)(0.f,(std::min)(byw,cyw)), maxwy=(std::max)(0.f,(std::max)(byw,cyw));
				for (int y=y0;y<=y1;++y) for (int x=x0;x<=x1;++x) {
					float u=((x-a.x)*cy-(y-a.y)*cx)/det;
					float v=(bx*(y-a.y)-by*(x-a.x))/det;
					float t=1-u-v;
					const bool interior=(std::min)({u,v,t})>=0.f;
					if ((std::min)({u,v,t})< -1e-5f) {
						if (!dilate) continue;
						// Closest point on the triangle in the world metric.
						const float pwx=x*g.sx-awx, pwy=y*g.sy-awy;
						if (pwx<minwx-kCarveDilate || pwx>maxwx+kCarveDilate ||
						    pwy<minwy-kCarveDilate || pwy>maxwy+kCarveDilate) continue;
						float best=1e30f, bt=0.f, bu=0.f, bv=0.f;
						auto seg=[&](float qx,float qy,float rx,float ry,
						             float t0,float u0,float v0,float t1,float u1,float v1) {
							const float ex=rx-qx, ey=ry-qy;
							const float ee=ex*ex+ey*ey;
							float s=ee>1e-12f?((pwx-qx)*ex+(pwy-qy)*ey)/ee:0.f;
							s=(std::min)(1.f,(std::max)(0.f,s));
							const float dx=pwx-(qx+s*ex), dy=pwy-(qy+s*ey);
							const float d2=dx*dx+dy*dy;
							if (d2<best) { best=d2; bt=t0+(t1-t0)*s; bu=u0+(u1-u0)*s; bv=v0+(v1-v0)*s; }
						};
						seg(0,0,bxw,byw, 1,0,0, 0,1,0);       // A-B
						seg(bxw,byw,cxw,cyw, 0,1,0, 0,0,1);   // B-C
						seg(cxw,cyw,0,0, 0,0,1, 1,0,0);       // C-A
						if (best>dil2) continue;
						t=bt; u=bu; v=bv;
					}
					int col=x;
					if (g.wrapX) {int period=int(g.samplesX); col=(x%period+period)%period;}
					if (col<0 || col>=int(g.samplesX)) continue;
					const size_t idx=size_t(y)*g.samplesX+col;
					const float px=col*g.sx-g.ox,py=y*g.sy-g.oy;
					const GreatHex* owner=ContainingGreatTile(cells,px,py);
					const bool in=owner!=nullptr;
					const bool receiver=mouth && InGreatTile(wetCells,px,py);
					uint16_t& h=g.h[idx];
					const bool mouthCore=mouth && interior && dilate && (receiver || in);
                    if ((!in || mouth) && (h>>8)*g.sz<=g.waterZ && !(pass && mouthCore)) continue;
					const float z=t*a.z+u*b.z+v*c.z;
					float w=(std::min)(1.f,(std::max)(0.f,t*a.weight+u*b.weight+v*c.weight));
					if (!in && !receiver) {
						// Pass 1 may also carve the core strip where the water
						// surface crosses a hex rim into a neighbouring tile:
						// CoastCarveWeight keeps dry/coastal ground protected.
						if (!pass || !inOrNearGreatTile(px,py,kCarveOuterRadius)) continue;
						w*=CoastCarveWeight(h,g);
					}
					if (w<=0) continue;
					remember(idx);
					auto it=touched.emplace(idx,Sample{h,h,false}).first;
					auto& sample=it->second;
					// Core triangles are dilated for terrain clearance. Only their
					// actual interior blocks beach paint from overlapping banks.
					if (shoreMat!=255 && haveMat) {
						if (!pass && interior) sample.submerged=true;
						if (pass && !dilate && in && !receiver && t*a.beach+u*b.beach+v*c.beach>0.f) {
							const float distance=t*a.distance+u*b.distance+v*c.distance;
							if (distance<sample.nearest) {
								sample.nearest=distance;
								sample.bank=shoreMat;
								const int biome=terrains[owner-cells.data()];
								const bool rocky=biome==7 || biome==8 || rockyCells[owner-cells.data()];
								const int kind=biome==2 ? 2 : rocky ? 5 : biome;
								if (bankRows && kind>=0 && kind<6 && bankRows[kind]!=255)
									sample.bank=bankRows[kind];
							}
						}
					}
					if (!pass) {
						if (sample.core) continue;
						sample.core=true;
						h=sample.target=packed(ProfileHeight(h,z,w));
						// SP64 has terrain material IDs rather than the EXE's
						// auxiliary type table. Use the local dry plateau material.
						if (haveMat && in && h<=0x88B8 && !receiver) {
							const int local=materials[size_t(owner-cells.data())];
							if (local<0) continue;
							const auto selected=uint8_t(local);
							changed |= g.mat[idx]!=selected;
							g.mat[idx]=selected;
						}
						continue;
					}
					// The exact B.w3 slots remain unknown. Reconstruct a
					// symmetric depth from signed barycentric bank coordinates.
					const float across=t*a.across+u*b.across+v*c.across;
					const float bend=t*a.bend+u*b.bend+v*c.bend;
					// Never expose the global ocean plane under an inland bed.
					const float safe=(std::min)(std::ceil((g.waterZ+kCarveFloorLift)/g.sz)*256.f,
					                            z-(kCarveUnderSurface+0.04f)*units);
					float bed=LowerBed(h,z,w,1-std::fabs(across),safe,bend,across);
                    if(mouthCore)
                        bed=EstuaryBed(bed/units,z/units,g.waterZ,across)*units;
                    sample.target=(std::min)(sample.target,packed(bed));
				}
			};
		for (const Seg& seg:segs) {
			auto strip=[&](Vertex p,Vertex q,Vertex r,Vertex s,bool dilate) {
				triangle(p,q,s,dilate,seg.mouth); triangle(p,s,r,dilate,seg.mouth);
			};
			const auto& a=seg.a; const auto& b=seg.b;
			const auto l=vertex(a,1),L=vertex(b,1),r=vertex(a,-1),R=vertex(b,-1);
			// Keep identical core triangles and edge ownership in both passes.
			// Interpolate remaining beach width in world units on the same
			// triangles as the slope. Keep heights and the water mesh untouched.
			auto beachStrip=[&](int side,Vertex p,Vertex q) {
				const int k=side>0?0:1;
				auto x=vertex(a,side,true,seg.outerA[k]),y=vertex(b,side,true,seg.outerB[k]);
				p.beach=seg.beachA[k]; q.beach=seg.beachB[k];
				x.beach=p.beach-seg.outerA[k]; y.beach=q.beach-seg.outerB[k];
				x.distance=seg.outerA[k]; y.distance=seg.outerB[k];
				if (side>0) strip(x,y,p,q,false);
				else strip(p,q,x,y,false);
			};
			if (pass) beachStrip(1,l,L);
			strip(l,L,vertex(a,0),vertex(b,0),true);
			strip(vertex(a,0),vertex(b,0),r,R,true);
			if (pass) beachStrip(-1,r,R);
		}
		if (!pass && stages) {
			stages->passAH = g.h;
			if (haveMat) stages->passAMat = g.mat;
		}
	}
	for (const auto& entry:touched) {
		g.h[entry.first]=entry.second.target;
		const uint8_t material=entry.second.bank;
		if (material!=255 && !entry.second.submerged && g.mat[entry.first]!=material) {
			g.mat[entry.first]=material;
			changed=true;
		}
		changed |= entry.second.original!=entry.second.target;
	}
	return changed;
}

// Stage-2 water-edge clearance. CarveChannel works from the plan sections;
// after ClipWideJoins the final generated mesh can contain a thin edge
// triangle whose water surface is slightly lower than the plan sample. Lower
// only the ground samples still above that final water surface, so a faded
// outer strip cannot expose an uncarved neighbour bank. Water geometry is
// never changed here.
inline size_t LowerWaterEdgePokes(const c5r::water::Mesh& mesh, size_t generatedVertices,
                                  c5r::heightfield::HeightGrid& g,
                                  std::unordered_map<size_t,uint32_t>* original = nullptr,
                                  const std::vector<P2>* riverDocks = nullptr,
                                  size_t extraWaterStart = size_t(-1),
                                  size_t* exposedSamples = nullptr)
{
	if (mesh.stride != 32 || mesh.ib.size() % 12 || g.h.empty() || g.samplesX == 0 || g.samplesY == 0)
		return 0;
	const float units = 255.0f / g.sz;
	auto packed = [](float v) { return uint16_t((std::max)(0.f, (std::min)(65535.f, v))); };
	const float safeZ = std::ceil((g.waterZ + kCarveFloorLift) / g.sz) * g.sz;
	const float* vb = reinterpret_cast<const float*>(mesh.vb.data());
	size_t changed = 0;
    std::vector<P2> sorted, nearby;
    if(riverDocks) {
        sorted=*riverDocks;
        std::sort(sorted.begin(),sorted.end(),[](P2 a,P2 b){return a.y<b.y;});
    }
	for (size_t off = 0; off + 12 <= mesh.ib.size(); off += 12) {
		uint32_t id[3];
		std::memcpy(id, mesh.ib.data() + off, 12);
		bool generated = false;
		for (int k = 0; k < 3; ++k)
			if (id[k] < generatedVertices || id[k] >= extraWaterStart) generated = true;
		if ((!generated && !riverDocks) || id[0] >= mesh.vb.size() / 32 || id[1] >= mesh.vb.size() / 32 || id[2] >= mesh.vb.size() / 32)
			continue;
		const float* v[3] = {vb + 8 * id[0], vb + 8 * id[1], vb + 8 * id[2]};
		const float minx = (std::min)({v[0][0], v[1][0], v[2][0]});
		const float maxx = (std::max)({v[0][0], v[1][0], v[2][0]});
		const float miny = (std::min)({v[0][1], v[1][1], v[2][1]});
		const float maxy = (std::max)({v[0][1], v[1][1], v[2][1]});
		nearby.clear();
        auto first=std::lower_bound(sorted.begin(),sorted.end(),miny-18.f,
            [](P2 p,float y){return p.y<y;});
        for(auto it=first;it!=sorted.end() && it->y<=maxy+18.f;++it) {
            P2 dock=*it;
            const float period=g.samplesX*g.sx;
            if(g.wrapX) dock.x-=std::round((dock.x-minx)/period)*period;
            if(dock.x>=minx-18 && dock.x<=maxx+18) nearby.push_back(dock);
        }
        if(!generated && nearby.empty()) continue;
        const int x0 = int(std::ceil((minx + g.ox) / g.sx));
		const int x1 = int(std::floor((maxx + g.ox) / g.sx));
		const int y0 = (std::max)(0, int(std::ceil((miny + g.oy) / g.sy)));
		const int y1 = (std::min)(int(g.samplesY) - 1, int(std::floor((maxy + g.oy) / g.sy)));
		const float bx = v[1][0] - v[0][0], by = v[1][1] - v[0][1];
		const float cx = v[2][0] - v[0][0], cy = v[2][1] - v[0][1];
		const float det = bx * cy - by * cx;
		if (std::fabs(det) < 1e-7f) continue;
		for (int y = y0; y <= y1; ++y) {
			for (int x = x0; x <= x1; ++x) {
				int col = x;
				if (g.wrapX) { int period = int(g.samplesX); col = (x % period + period) % period; }
				if (col < 0 || col >= int(g.samplesX)) continue;
				const float px = x * g.sx - g.ox, py = y * g.sy - g.oy;
				const float u = ((px - v[0][0]) * cy - (py - v[0][1]) * cx) / det;
				const float w = (bx * (py - v[0][1]) - by * (px - v[0][0])) / det;
				const float t = 1.0f - u - w;
				if ((std::min)({u, w, t}) < -1e-5f) continue;
				const float z = t * v[0][2] + u * v[1][2] + w * v[2][2];
				const size_t idx = size_t(y) * g.samplesX + size_t(col);
				const uint16_t old = g.h[idx];
				const float oldZ = old / units;
				// Only cut the actual water triangles around a tributary inlet.
                // The stock feeder outside this opening retains its original bed.
                float inlet=0.f;
                for(const P2& dock:nearby) {
                    float dx=px-dock.x,dy=py-dock.y;
                    inlet=(std::max)(inlet,BankSmooth((324.f-dx*dx-dy*dy)/260.f));
                }
                if(!generated && inlet<=0.f) continue;
                const float targetZ = (std::max)(safeZ, z - (kCarveUnderSurface + 0.04f + .85f*inlet));
				if (exposedSamples && float((std::min)(old,packed(targetZ*units)) >> 8)*g.sz >= z)
                    ++*exposedSamples;
                if (oldZ <= targetZ + 1e-4f) continue;
				if (original) original->emplace(idx, old);
				g.h[idx] = packed(targetZ * units);
				++changed;
			}
		}
	}
	return changed;
}

// Compatibility entry point for callers without a shared plan.
inline bool CarveChannel(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                         c5r::heightfield::HeightGrid& g, const std::vector<int>* mainStarts = nullptr,
                         std::unordered_map<size_t,uint32_t>* original = nullptr)
{
	RiverPlan plan;
	BuildRiverPlan(recs, n, w, h, g, plan, false);
	return CarveChannel(plan, recs, n, w, h, g, mainStarts, original);
}

}} // namespace srvrender::greatriver
