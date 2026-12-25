// srv_greatriver_shore.h - lake-shore style banks for the Great River ribbon.
//
// Plan A keeps the terrain heights untouched (no carved bed): the water ribbon
// sits just above the ground and the bank is drawn with the data Civ5 uses for
// a lake shore (coast strips): the Default coast style's HighBeach/LowBeach
// band terrain and the TerrainDef material rows they resolve to (the *Coast*
// terrain set). Only the field's material byte is written - the strip profile
// weights are 0, so no height changes - and the terrain shader then paints
// the shore texture along both banks, exactly like a lake shore.
#pragma once
#include "srv_greatriver.h"
#include "c5r/liveterrain/coastlines.h"
#include "c5r/liveterrain/coaststrips.h"

namespace srvrender { namespace greatriver {

inline size_t PaintLakeShore(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                             c5r::heightfield::HeightGrid& g,
                             const c5r::liveterrain::CoastStyles& styles,
                             const c5r::liveterrain::StripMaterials& mats, int kind = 0)
{
	if (g.mat.empty() || g.mat.size() != g.h.size()) return 0;
	const auto& st = styles.lookup(kind);
	const uint8_t matHigh = mats.resolveBand(st.terrainHigh);
	const uint8_t matLow = mats.resolveBand(st.terrainLow);
	const uint8_t noMat = c5r::liveterrain::kNoMaterial;
	if (matHigh == noMat && matLow == noMat) return 0;
	// Coast-style offsets (samples): line 1 = HighBeach, line 3 = LowBeach.
	const float hbOff = st.offset[1] < 0.0f ? -st.offset[1] : 1.5f;
	const float lbOff = st.offset[3] > 0.0f ? st.offset[3] : 1.5f;
	std::vector<RiverPath> paths;
	BuildPaths(recs, n, w, h, g, paths);
	if (paths.empty()) return 0;
	const std::vector<GreatHex> cells = BuildGreatHexes(recs, w, h, g, false);
	if (cells.empty()) return 0;
	struct Seg { P2 a, b, na, nb; float sela, selb, serra, serrb; };
	std::vector<Seg> segs;
	float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
	for (const RiverPath& rp : paths) {
		if (rp.waterPriority != 0) continue;   // main stems only
		const auto sections = BuildBankSections(rp, g);
		for (size_t i = 0; i + 1 < sections.size(); ++i) {
			const BankSection& a = sections[i];
			const BankSection& b = sections[i + 1];
			// BankSection: centre is already shifted; half widths are 8 * scale * factor.
			const float haL = a.leftHalf(), haR = a.rightHalf();
			const float hbL = b.leftHalf(), hbR = b.rightHalf();
			segs.push_back({a.centre, b.centre, a.normal, b.normal, haL, hbL, haR, hbR});
			minx = (std::min)(minx, (std::min)(a.centre.x, b.centre.x));
			maxx = (std::max)(maxx, (std::max)(a.centre.x, b.centre.x));
			miny = (std::min)(miny, (std::min)(a.centre.y, b.centre.y));
			maxy = (std::max)(maxy, (std::max)(a.centre.y, b.centre.y));
		}
	}
	if (segs.empty()) return 0;
	const float pad = (kRibbonHalfWidth + hbOff + lbOff) * 2.0f + 8.0f;
	minx -= pad; maxx += pad; miny -= pad; maxy += pad;
	const int c0 = (std::max)(0, static_cast<int>(std::floor((minx + g.ox) / g.sx)) - 1);
	const int c1 = (std::min)(static_cast<int>(g.samplesX) - 1, static_cast<int>(std::ceil((maxx + g.ox) / g.sx)) + 1);
	const int r0 = (std::max)(0, static_cast<int>(std::floor((miny + g.oy) / g.sy)) - 1);
	const int r1 = (std::min)(static_cast<int>(g.samplesY) - 1, static_cast<int>(std::ceil((maxy + g.oy) / g.sy)) + 1);
	size_t changed = 0;
	for (int r = r0; r <= r1; ++r) {
		const float py = r * g.sy - g.oy;
		for (int c = c0; c <= c1; ++c) {
			const float px = c * g.sx - g.ox;
			bool inGreat = false;
			for (const GreatHex& cell : cells) {
				if (px < cell.minx || px > cell.maxx || py < cell.miny || py > cell.maxy) continue;
				bool inside = true;
				for (int e = 0; e < 6; ++e) {
					const P2& a = cell.c[e];
					const P2& b = cell.c[(e + 1) % 6];
					if ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x) < -0.01f) { inside = false; break; }
				}
				if (inside) { inGreat = true; break; }
			}
			if (!inGreat) continue;
			float bestD2 = 1e30f, bestS = 0.0f;
			for (const Seg& sg : segs) {
				const float dx = sg.b.x - sg.a.x, dy = sg.b.y - sg.a.y;
				const float dd = dx * dx + dy * dy;
				float t = dd > 1e-9f ? ((px - sg.a.x) * dx + (py - sg.a.y) * dy) / dd : 0.0f;
				t = (std::min)(1.0f, (std::max)(0.0f, t));
				const float qx = sg.a.x + t * dx, qy = sg.a.y + t * dy;
				const float ex = px - qx, ey = py - qy;
				const float d2 = ex * ex + ey * ey;
				if (d2 >= bestD2) continue;
				bestD2 = d2;
				const float d = std::sqrt(d2);
				const float nx = sg.na.x + (sg.nb.x - sg.na.x) * t;
				const float ny = sg.na.y + (sg.nb.y - sg.na.y) * t;
				const float lat = ex * nx + ey * ny;
				const float half = lat >= 0.0f ? sg.sela + (sg.selb - sg.sela) * t
				                               : sg.serra + (sg.serrb - sg.serra) * t;
				bestS = d - half;   // > 0: outside the water (land side); < 0: inside
			}
			uint8_t want = noMat;
			if (bestS >= 0.0f && bestS <= hbOff) want = matHigh;
			else if (bestS < 0.0f && bestS >= -lbOff) want = matLow;
			if (want == noMat) continue;
			uint8_t& mv = g.mat[static_cast<size_t>(r) * g.samplesX + static_cast<size_t>(c)];
			if (mv != want) { mv = want; ++changed; }
		}
	}
	return changed;
}

}} // namespace srvrender::greatriver
