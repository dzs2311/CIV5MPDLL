// Terrain decals follow each bank independently. V samples the feathered
// half of the existing soil textures. U advances by world arc length.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "c5r/bake/grid.h"
#include "c5r/decal/decal.h"
#include "srv_greatriver.h"

namespace srvrender { namespace greatriver {

struct BankRawVertex { float x, y, u, v; };

// Keep the dense soil below the water fade, exposing the feathered margin on land.
static const float kVWaterEdge = 0.78f;
static const float kVLandEdge = 0.54f;
static const float kBankTextureWidth = 2048.0f;
static const float kBankTextureHeight = 256.0f;
// U advances so that the texture keeps square texels in world space: the strip
// covers (kVWaterEdge - kVLandEdge) of the texture height over the strip width
// (inner = half the ribbon half-width, outer = kBankDecalOuter, at scale 1).
// The strip used to advance one repeat per 64 world units, compressing the
// bank pattern ~4x along the river and stretching it ~5x across the bank.
static const float kBankDecalOuter = 11.4f;   // narrower bank strip (was kCarveOuterRadius 18)
static const float kBankStripWorldWidth =
    kBankDecalOuter - 0.48f * kRibbonHalfWidth;
static const float kBankUvPerWorld =
    (kVWaterEdge - kVLandEdge) * kBankTextureHeight / (kBankTextureWidth * kBankStripWorldWidth);

// Restrict delta fans to connected receiving waters. A tiny lake or pond
// has the same plot type as the sea, but needs its existing plain banks.
inline bool DeltaOpenWater(const SrvFeed::PlotRecord* recs, uint32_t w, uint32_t h,
                           bool wrap, size_t receiver)
{
	if (!w || receiver>=size_t(w)*h || recs[receiver].plotType!=3) return false;
	std::vector<size_t> wet{receiver};
	for (size_t i=0;i<wet.size();++i) {
		int row=int(wet[i]/w);
		for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
			if (dy && dx==(row%2?-1:1)) continue;
			int x=int(wet[i]%w)+dx,y=row+dy;
			if (wrap) x=(x+int(w))%int(w);
			if (x<0 || x>=int(w) || y<0 || y>=int(h)) continue;
			size_t j=size_t(y)*w+x;
			if (recs[j].plotType!=3 || std::find(wet.begin(),wet.end(),j)!=wet.end()) continue;
			wet.push_back(j);
			if (wet.size()>=10) return true;
		}
	}
	return false;
}

struct DeltaFan {
	size_t land;
	float shore, length;
	std::vector<GreatHex> clip;
};

// Measure from the actual pre-carve shoreline, not the receiving tile centre.
// The mouth ribbon extends below sea level; leave its water and depth unchanged.
inline bool PlanDeltaFan(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                         const c5r::heightfield::HeightGrid& g, const RiverPath& rp,
                         const std::vector<BankSection>& sections, bool back, DeltaFan& fan)
{
	if (rp.waterPriority || rp.joinsStem || !(back?rp.backWater:rp.frontWater)) return false;
	size_t water=back?rp.backReceiver:rp.frontReceiver;
	if (size_t(w)*h!=n || water>=n || !DeltaOpenWater(recs,w,h,g.wrapX,water)) return false;
	size_t i=back?sections.size()-1:0;
	const float end=sections[i].along;
	while (RiverTerrainZ(g,sections[i].centre)<g.waterZ) {
		if (back?i==0:i+1==sections.size()) return false;
		i=back?i-1:i+1;
	}
	fan.shore=sections[i].along;
	const float inland=back?fan.shore-sections.front().along:sections.back().along-fan.shore;
	if (inland<32.f || std::fabs(end-fan.shore)<3.f) return false;
	fan.length=(std::min)(28.f,inland*.48f);
	const float period=g.wrapX?c5r::arc::worldWidth(g):0.f;
	float best=48.f*48.f;
	fan.land=n;
	const float target=fan.shore+(back?-1.f:1.f)*fan.length*.62f;
	while (back?(i && sections[i].along>target):(i+1<sections.size() && sections[i].along<target))
		i=back?i-1:i+1;
	for (size_t j=0;j<n;++j) if (IsGreatRiver(recs[j])) {
		float p[2];
		c5r::arc::plotToWorldXY(g,int(j%w),int(j/w),p);
		float dx=sections[i].centre.x-p[0],dy=sections[i].centre.y-p[1];
		if (period>0) dx-=period*std::round(dx/period);
		if (dx*dx+dy*dy<best) { best=dx*dx+dy*dy; fan.land=j; }
	}
	if (fan.land==n || !RillEligible(recs[fan.land])) return false;
	const std::set<size_t> tiles{fan.land,water};
	fan.clip=BuildGreatHexes(recs,w,h,g,true,&tiles);
	return !fan.clip.empty();
}

using MouthSample = std::array<float, 3>; // world x, y, radius
inline void BuildBankDecals(const RiverPlan& plan, const SrvFeed::PlotRecord* recs, size_t n,
                            uint32_t w, uint32_t h, const c5r::heightfield::HeightGrid& g,
                            c5r::decal::DecalSet& out,
                            std::vector<MouthSample>* mouths = nullptr, bool mouthsOnly = false)
{
	if (mouths) mouths->clear();
	out = c5r::decal::DecalSet();
	// R5.0 diagnostic layer selection. Unset = production. K = bank strip,
	// A = rills, B = sediment, C = fringe, D = deltas, 0 = bare water.
	// Filter at emission so hiding a layer cannot change other placements.
	const char* layers=std::getenv("SP_GR_LAYERS");
	auto enabled=[&](char layer) {
		if (!layers || !*layers) return true;
		for (auto p=layers; *p; ++p) if (*p==layer) return true;
		return false;
	};
	// 0: the lake-shore bank look (sand/soil texture, same alpha profile as
	// riverbank_d.dds); 1-2: height/spec slots; 3-5: meadow, steppe and rock.
	out.textures.push_back("sp_lakeshore_bank_d.dds");
	out.textures.push_back("grey.dds");
	out.textures.push_back("blank_texture.dds");
	out.textures.push_back("sp_bank_meadow_d.dds");
	out.textures.push_back("sp_bank_steppe_d.dds");
	out.textures.push_back("sp_bank_rock_d.dds");
	// Four shapes, each followed by its dry-bank variant.
	out.textures.push_back("sp_rill_d.dds");
	out.textures.push_back("sp_rill_dry_d.dds");
	out.textures.push_back("sp_rill_creek_d.dds");
	out.textures.push_back("sp_rill_creek_dry_d.dds");
	out.textures.push_back("sp_rill_fork_d.dds");
	out.textures.push_back("sp_rill_fork_dry_d.dds");
	out.textures.push_back("sp_rill_bar_d.dds");
	out.textures.push_back("sp_rill_bar_dry_d.dds");
	const uint32_t siltBase=uint32_t(out.textures.size());
	out.textures.push_back("sp_silt_fan_d.dds");
	out.textures.push_back("sp_silt_fan_dry_d.dds");
	out.textures.push_back("sp_silt_shoal_d.dds");
	out.textures.push_back("sp_silt_shoal_dry_d.dds");
	out.textures.push_back("sp_silt_oxbow_d.dds");
	out.textures.push_back("sp_silt_oxbow_dry_d.dds");
	out.textures.push_back("sp_silt_cut_d.dds");
	out.textures.push_back("sp_silt_cut_dry_d.dds");
	const uint32_t fringeBase=uint32_t(out.textures.size());
	out.textures.push_back("sp_fringe_reed_d.dds");
	out.textures.push_back("sp_fringe_sedge_d.dds");
	out.textures.push_back("sp_fringe_gravel_d.dds");
	out.textures.push_back("sp_fringe_scrub_d.dds");
	out.textures.push_back("sp_fringe_shingle_d.dds");
	out.textures.push_back("sp_fringe_sandstone_d.dds");
	const uint32_t deltaBase=uint32_t(out.textures.size());
	out.textures.push_back("sp_delta_reed_d.dds");
	out.textures.push_back("sp_delta_sand_d.dds");
	out.textures.push_back("sp_delta_fork_d.dds");
	out.textures.push_back("sp_delta_fan_d.dds");
	struct Spot { P2 p; uint32_t seed; size_t tile; };
	std::vector<Spot> spots;
	std::vector<P2> placed;
	const uint32_t texLake = 0;
	const auto& paths = plan.paths;
	if (paths.empty()) return;
	struct Site { P2 p; uint32_t tex; };
	std::vector<Site> sites;
	for (size_t i = 0; i < n; ++i) {
		if (recs[i].plotType==3 || recs[i].known==0) continue;
		// Only index the channel and its land neighbours.
		bool nearby=false;
		for (int dy=-1;dy<=1 && !nearby;++dy) for (int dx=-1;dx<=1;++dx) {
			if (dy && dx==((i/w)%2 ? -1 : 1)) continue;
			int x=int(i%w)+dx,y=int(i/w)+dy;
			if (g.wrapX) x=(x+int(w))%int(w);
			if (x>=0 && x<int(w) && y>=0 && y<int(h) && IsGreatRiver(recs[size_t(y)*w+x])) {
				nearby=true;
				break;
			}
		}
		if (!nearby) continue;
		float p[2];
		c5r::arc::plotToWorldXY(g, int(i % w), int(i / w), p);
		const int t = recs[i].terrain;
		const uint32_t tex = recs[i].plotType <= 1 || t == 3 || t == 4 ? 5u :
		                     t == 0 ? 3u : t == 1 ? 4u : texLake;
		sites.push_back({{p[0], p[1]}, tex});
		const auto& r=recs[i];
		if (IsGreatRiver(r) && RillEligible(r)) {
			uint32_t seed=(uint32_t(i)+1u)*2654435761u;
			seed ^= seed>>16;
			spots.push_back({{p[0],p[1]},seed,i});
		}
	}
	const float period = g.wrapX ? c5r::arc::worldWidth(g) : 0.0f;
	const std::vector<GreatHex> cells = BuildGreatHexes(recs, w, h, g, true);
	if (cells.empty()) return;
	// World-space hexes, to find where a main stem leaves the Great River plots
	// (the decal is clipped to those, so the mouth taper must finish there).
	const std::vector<GreatHex> cellsW = BuildGreatHexes(recs, w, h, g, false);
	auto inGreatWorld = [&](const P2& p) {
		for (const GreatHex& cell : cellsW) {
			if (p.x < cell.minx || p.x > cell.maxx || p.y < cell.miny || p.y > cell.maxy) continue;
			bool inside = true;
			for (int e = 0; e < 6; ++e) {
				const P2& a = cell.c[e];
				const P2& b = cell.c[(e + 1) % 6];
				if ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) < -0.01f) { inside = false; break; }
			}
			if (inside) return true;
		}
		return false;
	};
	static const float kMouthTaperLen = 7.0f;
	auto smooth01 = [](float t) {
		t = (std::max)(0.0f, (std::min)(1.0f, t));
		return t * t * (3.0f - 2.0f * t);
	};

	auto toSample = [&g](const P2& p) -> P2 {
		return {(p.x + g.ox) / g.sx, (p.y + g.oy) / g.sy};
	};

	for (size_t pi = 0; pi < paths.size(); ++pi) {
		const RiverPath& rp = paths[pi];
		const bool connector=rp.waterPriority==2 && !rp.forkBanks.empty();
		if (!rp.bankDecal && !connector) continue;
		if (pi >= plan.sections.size() || pi >= plan.junctionBanks.size()) continue;
		const std::vector<BankSection>& sections = plan.sections[pi];
		if (sections.size() < 2) continue;
		const size_t np = sections.size();
		std::vector<float> cum(np, 0.0f);
		for (size_t i = 1; i < np; ++i) cum[i] = sections[i].along;
		const float totalAlong = cum.empty() ? 0.0f : cum.back();
		for (size_t i = 0; i < np; ++i) {
			const auto& s = sections[i];
			const bool mouth = (rp.frontWater && cum[i] < kMouthFlareLen) ||
			                   (rp.backWater && totalAlong - cum[i] < kMouthFlareLen);
			if (mouth) {
				if (mouths) mouths->push_back({s.centre.x, s.centre.y, 0.85f * (std::min)(s.leftHalf(), s.rightHalf())});
			}
		}
		if (mouthsOnly) continue;
		// Along-coordinate where the main stem leaves the Great River plots.
		float mouthTaperStart = 0.0f, mouthTaperEnd = totalAlong;
		if (rp.frontWater) {
			for (size_t i = 0; i < np; ++i) {
				if (inGreatWorld(sections[i].centre)) { mouthTaperStart = cum[i]; break; }
			}
		}
		if (rp.backWater) {
			for (size_t i = np; i-- > 0;) {
				if (inGreatWorld(sections[i].centre)) { mouthTaperEnd = cum[i]; break; }
			}
		}
		const auto& joins=plan.junctionBanks[pi];
		DeltaFan fans[2]={};
		const bool hasFan[2]={PlanDeltaFan(recs,n,w,h,g,rp,sections,false,fans[0]),
		                      PlanDeltaFan(recs,n,w,h,g,rp,sections,true,fans[1])};
		for (int side = -1; side <= 1; side += 2) {
			std::vector<uint32_t> material(np, texLake);
			for (size_t i=0;i<np;++i) {
				const auto& s=sections[i];
				const float reach=side*((side>0?s.leftHalf():s.rightHalf())+12.f);
				const P2 probe{s.centre.x+reach*s.normal.x,s.centre.y+reach*s.normal.y};
				float best = 38.f*38.f;
				for (const Site& site : sites) {
					float dx = probe.x - site.p.x;
					if (period > 0) dx -= period * std::round(dx / period);
					const float dy = probe.y - site.p.y;
					const float d = dx*dx + dy*dy;
					if (d < best) { best = d; material[i] = site.tex; }
				}
			}

			// Fade both materials into the terrain at their shared cross section.
			std::vector<float> innerV(np, kVWaterEdge);
			for (size_t i = 1; i + 1 < np; ++i) {
				if (material[i] == material[i-1]) continue;
				size_t j = i;
				while (j && cum[i] - cum[j-1] < 6.0f) --j;
				for (; j < np && cum[j] - cum[i] < 6.0f; ++j) {
					const float f = BankSmooth(std::fabs(cum[j] - cum[i]) / 6.0f);
					innerV[j] = (std::min)(innerV[j], kVLandEdge + f * (kVWaterEdge - kVLandEdge));
				}
			}
			std::vector<P2> inner(np), outer(np);
			for (size_t i = 0; i < np; ++i) {
				const BankSection& s = sections[i];
				const P2 nrm{s.normal.x * side, s.normal.y * side};
				const float f = side > 0 ? s.leftFactor : s.rightFactor;
				// Start the decal inside the water's geometric edge: the stock
				// water alpha fades out over the outer ~30% of the ribbon, so a
				// decal starting at the ribbon edge left a strip of bare land
				// between the visible water and the bank. 0.5 = under the fade.
				float innerR = 0.48f * (side > 0 ? s.leftHalf() : s.rightHalf());
				// A broken, narrow wet margin; wider sediment shelves on inside bends.
				const float grain = 0.48f*std::sin(cum[i]*0.61f + side) +
				                    0.65f*std::sin(cum[i]*0.22f + 2.1f*side);
				float outerR = (kBankDecalOuter + 1.7f*side*s.bend + grain) * s.scale * f;
				if(s.pool>0.f) {
                    float half=side>0?s.leftHalf():s.rightHalf();
                    outerR+=s.pool*(half+2.4f+grain-outerR);
                }
                outerR = (std::max)(outerR, innerR + 1.0f);
				if (rp.frontWater || rp.backWater) {
					float tm = 1.0f;
					if (rp.frontWater) tm *= smooth01((cum[i] - mouthTaperStart) / kMouthTaperLen);
					if (rp.backWater) tm *= smooth01((mouthTaperEnd - cum[i]) / kMouthTaperLen);
					// Fade the strip at the shoreline without sweeping sand across the water.
					outerR = innerR + (outerR - innerR) * tm;
				}
				// Vary exposed sediment by curvature and substrate. Keep
				// dark texels underwater and avoid stacking soil at a merge.
				const float sediment=material[i]==5u?0.64f:material[i]==texLake?1.12f:0.91f;
				// Vary the exposed shelf on main stems only. World-space
				// variation stays put if the upstream path gets re-sampled.
				// Keep the original taper near mouths, forks and tributaries.
				if (rp.waterPriority==0 && !rp.joinsStem && !connector) {
					const float alongBank=s.centre.x*.081f+s.centre.y*.053f+side*2.4f;
					const float pocket=smooth01(.45f+.36f*std::sin(alongBank)
					                            +.23f*std::sin(s.centre.y*.17f-s.centre.x*.12f+side));
					const float inside=smooth01(.5f+.5f*side*s.bend);
					const float room=smooth01((cum[i]-mouthTaperStart-8.f)/12.f)
					                *smooth01((mouthTaperEnd-cum[i]-8.f)/12.f);
					const float soil=material[i]==5u?.25f:material[i]==texLake?1.f:.72f;
					const float shelf=soil*(3.2f*pocket*inside-.45f)-.65f*(1.f-inside);
					outerR=(std::max)(innerR+1.f,outerR+room*shelf*s.scale*f);
				}
				float reveal=1-joins[i][side>0?0:1];
				if (rp.joinsStem) reveal*=smooth01((totalAlong-cum[i])/17.f);
				if (connector) reveal*=smooth01(cum[i]/14.f)*smooth01((totalAlong-cum[i])/15.f);
				outerR=innerR+(outerR-innerR)*sediment*reveal;
				// Anchor the opaque soil to the water fade, independently of shelf width.
				// Keep the existing material transition and junction fades multiplicative.
				float wetV=kVWaterEdge;
				if (rp.waterPriority==0 && !rp.joinsStem && !connector && material[i]!=5u) {
					const float halfWidth=side>0?s.leftHalf():s.rightHalf();
					const float span=outerR-innerR;
					const float targetV=material[i]==texLake?.752f:.725f;
					const float available=outerR-.93f*halfWidth;
					if (available>0.f)
						wetV=(std::min)(.96f,(std::max)(wetV,kVLandEdge+(targetV-kVLandEdge)*span/available));
				}
				innerV[i]=kVLandEdge+(innerV[i]-kVLandEdge)*reveal*(wetV-kVLandEdge)/(kVWaterEdge-kVLandEdge);
				inner[i] = toSample({s.centre.x + nrm.x * innerR, s.centre.y + nrm.y * innerR});
				outer[i] = toSample({s.centre.x + nrm.x * outerR, s.centre.y + nrm.y * outerR});
			}
			std::vector<BankRawVertex> raw;
			raw.reserve((np - 1) * 6);
			uint32_t runTex = 0xFFFFFFFFu;
			float runMinX = 1e30f, runMaxX = -1e30f, runMinY = 1e30f, runMaxY = -1e30f;
			// Flush the accumulated run as one decal.
			auto flush = [&]() {
				const char layer=runTex>=deltaBase?'D':runTex>=fringeBase?'C':
				                 runTex>=siltBase?'B':runTex>=6?'A':'K';
				if (enabled(layer) && !raw.empty() && runTex != 0xFFFFFFFFu && runMaxX > runMinX && runMaxY > runMinY) {
					c5r::decal::Decal dec;
					dec.rect[0] = runMinX; dec.rect[1] = runMinY; dec.rect[2] = runMaxX; dec.rect[3] = runMaxY;
					dec.priority = runTex>=fringeBase ? 0.48f : runTex>=6 ? 0.45f : 0.4f;
					dec.pass = 0;
					dec.texture[0] = runTex; dec.texture[1] = 1; dec.texture[2] = 2;
					dec.firstVertex = static_cast<uint32_t>(out.vertices.size());
					dec.vertexCount = static_cast<uint32_t>(raw.size());
					dec.listOrder = static_cast<uint32_t>(out.decals.size());
					const float ix = 1.0f / (runMaxX - runMinX), iy = 1.0f / (runMaxY - runMinY);
					for (const BankRawVertex& v : raw) {
						out.vertices.push_back(c5r::decal::DecalVertex{
							c5r::bake::floatToHalf((v.x - runMinX) * ix),
							c5r::bake::floatToHalf((v.y - runMinY) * iy),
							c5r::bake::floatToHalf(v.u),
							c5r::bake::floatToHalf(v.v)});
					}
					out.decals.push_back(dec);
				}
				raw.clear();
				runTex = 0xFFFFFFFFu;
				runMinX = 1e30f; runMaxX = -1e30f; runMinY = 1e30f; runMaxY = -1e30f;
			};
			float bankU = 0.0f;
			for (size_t i = 0; i + 1 < np; ++i) {
				const float f0 = side > 0 ? sections[i].leftFactor : sections[i].rightFactor;
				const float f1 = side > 0 ? sections[i + 1].leftFactor : sections[i + 1].rightFactor;
				const float sf = (std::max)(0.05f, 0.5f * (sections[i].scale * f0 + sections[i + 1].scale * f1));
				const uint32_t tex = material[i];
				if (tex != runTex) { flush(); runTex = tex; }
				const float u0 = bankU;
				const float u1 = u0+(cum[i+1]-cum[i])*kBankUvPerWorld/sf;
				bankU = u1;
				const BankRawVertex a{inner[i].x, inner[i].y, u0, innerV[i]};
				const BankRawVertex b{outer[i].x, outer[i].y, u0, kVLandEdge};
				const BankRawVertex c{outer[i + 1].x, outer[i + 1].y, u1, kVLandEdge};
				const BankRawVertex d{inner[i + 1].x, inner[i + 1].y, u1, innerV[i+1]};
				const BankRawVertex quad[2][3] = {{a, b, c}, {a, c, d}};
				for (const BankRawVertex* t : quad) {
					runMinX = (std::min)(runMinX, (std::min)(t[0].x, (std::min)(t[1].x, t[2].x)));
					runMaxX = (std::max)(runMaxX, (std::max)(t[0].x, (std::max)(t[1].x, t[2].x)));
					runMinY = (std::min)(runMinY, (std::min)(t[0].y, (std::min)(t[1].y, t[2].y)));
					runMaxY = (std::max)(runMaxY, (std::max)(t[0].y, (std::max)(t[1].y, t[2].y)));
					float tri[3][4];
					for (int k = 0; k < 3; ++k) {
						tri[k][0] = t[k].x;
						tri[k][1] = t[k].y;
						tri[k][2] = t[k].u;
						tri[k][3] = t[k].v;
					}
					EmitClippedTriangle<4>(tri, cells, [&](const float* p0, const float* p1, const float* p2) {
						raw.push_back({p0[0], p0[1], p0[2], p0[3]});
						raw.push_back({p1[0], p1[1], p1[2], p1[3]});
						raw.push_back({p2[0], p2[1], p2[2], p2[3]});
					});
				}
			}
			flush();

			std::set<size_t> reserved;
			// A distributary opens from the fading edge of the main stem.
			// U always increases seaward; V increases away from the channel.
			for (int end=0;end<2;++end) {
				if (!hasFan[end]) continue;
				const auto& fan=fans[end];
				const bool dry=recs[fan.land].terrain==2;
				const bool broad=(side>0)==bool((uint32_t(fan.land)*2654435761u)>>31);
				const float width=broad?17.f:11.f;
				const float length=fan.length*(broad?1.f:.79f);
				runTex=deltaBase+(broad?2u:0u)+unsigned(dry);
				bool valid=true;
				BankRawVertex prev[2]={};
				bool havePrev=false;
				for (size_t k=0;k<np;++k) {
					const size_t j=end?k:np-1-k;
					const float distance=(cum[j]-fan.shore)*(end?1.f:-1.f);
					if (distance < -length-2.f || distance > 8.f) continue;
					if (joins[j][0]>0 || joins[j][1]>0) { valid=false; break; }
					const auto& s=sections[j];
					const float u=smooth01((distance+length)/(length+6.f));
					const float half=side>0?s.leftHalf():s.rightHalf();
					const float innerR=(std::max)(.67f*half,4.8f);
					BankRawVertex next[2];
					for (int t=0;t<2;++t) {
						const float r=side*(innerR+t*(5.f+width*u));
						const P2 p=toSample({s.centre.x+s.normal.x*r,s.centre.y+s.normal.y*r});
						next[t]={p.x,p.y,u,float(t)};
					}
					if (havePrev) {
						const BankRawVertex tris[2][3]={{prev[0],prev[1],next[1]},{prev[0],next[1],next[0]}};
						for (const auto& tri:tris) {
							float v[3][4];
							for (int t=0;t<3;++t) {
								const auto& p=tri[t];
								v[t][0]=p.x; v[t][1]=p.y; v[t][2]=p.u; v[t][3]=p.v;
							}
							const float area=(v[1][0]-v[0][0])*(v[2][1]-v[0][1])-
							                 (v[1][1]-v[0][1])*(v[2][0]-v[0][0]);
							if (area*side*(end?1:-1)>=0.f) { valid=false; break; }
							EmitClippedTriangle<4>(v,fan.clip,[&](const float* a,const float* b,const float* c) {
								for (auto p:{a,b,c}) {
									runMinX=(std::min)(runMinX,p[0]); runMaxX=(std::max)(runMaxX,p[0]);
									runMinY=(std::min)(runMinY,p[1]); runMaxY=(std::max)(runMaxY,p[1]);
									raw.push_back({p[0],p[1],p[2],p[3]});
								}
							});
						}
					}
					if (!valid) break;
					prev[0]=next[0]; prev[1]=next[1]; havePrev=true;
				}
				if (!valid) raw.clear();
				else if (!raw.empty()) reserved.insert(fan.land);
				flush();
			}

			// Cosmetic side channels stay inside one undeveloped flat plot.
			if (rp.waterPriority || rp.joinsStem || connector) continue;
			for (const auto& site:spots) {
				if (reserved.count(site.tile)) continue;
				const bool rill=site.seed%100<45;
				const bool chosenSide=((site.seed>>9)&1u)==unsigned(side>0);
				// The opposite bank of a side channel remains available for vegetation.
				auto dist2=[&](P2 p) {
					float x=p.x-site.p.x,y=p.y-site.p.y;
					if (period>0) x-=period*std::round(x/period);
					return x*x+y*y;
				};
				bool ok=true;
				if (rill && chosenSide) for (P2 p:placed) if (dist2(p)<85.f*85.f) ok=false;
				if (!ok) continue;
				size_t mid=np;
				float best=256.f;
				for (size_t j=0;j<np;++j) {
					float d=dist2(sections[j].centre);
					if (d<best) { mid=j; best=d; }
				}
				if (mid==np) continue;
				float span=rill ? 11.f+float((site.seed>>12)%5) : 9.f+float((site.seed>>12)%9);
				size_t a=mid,b=mid;
				while (a && cum[mid]-cum[a]<span) --a;
				while (b+1<np && cum[b]-cum[mid]<span) ++b;
				if (b-a<5 || cum[a]<mouthTaperStart+16 || cum[b]>mouthTaperEnd-16) continue;
				const bool dry=material[mid]==texLake;
				// World-aligned clusters keep the baked sunlight direction fixed.
				// Give the channel side and detached oxbows a clear margin.
				uint32_t salt=(site.seed^(side>0?0x874da93bu:0x34c681f5u))*0x85ebca6bu;
				salt^=salt>>16;
				const auto& station=sections[mid];
				const float turnHere=station.bend*side;
				const bool rocky=turnHere<-.16f || material[mid]==5u;
				bool open=(!rill || !chosenSide) && (rocky || turnHere>.18f || !chosenSide);
				for (size_t j=a;j<=b && open;++j)
					if (joins[j][0]>0 || joins[j][1]>0) open=false;
				if (open && salt%100<(dry && rocky?53u:78u)) {
					const float size=3.6f+.22f*float((salt>>7)%10);
					const float radius=station.ribbonHalf()+size+(rocky?1.9f:4.4f);
					const float along=float((salt>>12)%11)-5.f;
					const P2 pos{station.centre.x+side*radius*station.normal.x-along*station.normal.y,
					             station.centre.y+side*radius*station.normal.y+along*station.normal.x};
					// The visible cluster fits within 90% of its half-size.
					// Check nearby sections too, particularly on tight inside bends.
					for (size_t j=a;j<=b;++j) {
						const auto& q=sections[j];
						if (std::hypot(q.centre.x-pos.x,q.centre.y-pos.y)<q.ribbonHalf()+size*.92f)
							open=false;
					}
					if (open && dist2(pos)<(31.f-1.42f*size)*(31.f-1.42f*size) &&
					    RiverGroundZ(g,pos.x,pos.y)>g.waterZ) {
						const bool stone=rocky || (!dry && ((salt>>5)%4)==0);
						const uint32_t variant=dry?(stone?5u:3u):stone?(salt&1u?2u:4u):
						                       material[mid]==4u?1u:((salt>>4)&1u);
						runTex=fringeBase+variant;
						P2 lo=toSample({pos.x-size,pos.y-size}),hi=toSample({pos.x+size,pos.y+size});
						runMinX=lo.x; runMinY=lo.y; runMaxX=hi.x; runMaxY=hi.y;
						BankRawVertex tl{lo.x,hi.y,0,0},tr{hi.x,hi.y,1,0},
						              bl{lo.x,lo.y,0,1},br{hi.x,lo.y,1,1};
						raw.insert(raw.end(),{tl,bl,br,tl,br,tr});
						flush();
					}
				}
				if (rill && !chosenSide) continue;
				const uint32_t shape=(site.seed>>20)&3u;
				// Sediment lives on the exposed shelf. Do not paint into the
				// navigation lane or change height samples used by ship placement.
				enum BankDetail { Rill, Fan, Shoal, Oxbow, Cut };
				BankDetail detail=Rill;
				if (!rill) {
					float turn=0.f, width=0.f;
					for (size_t j=a;j<b;++j) {
						const float wj=(cum[j+1]-cum[j])/(cum[b]-cum[a]);
						turn+=wj*side*sections[j].bend;
						width+=wj*sections[j].ribbonHalf();
					}
					if (width<5.5f) continue;
					// Leave occasional unmarked banks between consecutive turns.
					if (!chosenSide && ((site.seed>>24)%4)==0) continue;
					if (turn>.18f) detail=Fan;
					else if (turn<-.18f) detail=Cut;
					else if (!chosenSide) continue;
					else if (width>=7.6f && shape!=0) detail=Shoal;
					else detail=Oxbow;
				}
				runTex=(rill?6u+2*shape:siltBase+2u*uint32_t(detail-Fan))+unsigned(dry);
				float reach=(dry ? 6.f : 8.f)+float((site.seed>>16)%4);
				BankRawVertex prev[2]={};
				for (size_t j=a;j<=b && ok;++j) {
					if (material[j]==5 || joins[j][0]>0 || joins[j][1]>0) { ok=false; break; }
					const auto& s=sections[j];
					float u=(cum[j]-cum[a])/(cum[b]-cum[a]);
					float wave=std::sin(3.141593f*u);
					float half=side>0?s.leftHalf():s.rightHalf();
					// A single submerged mouth. Keep sediment masks on the original U axis.
					const float t=rill && (site.seed&1u) ? 1.f-u : u;
					float offset=.62f*half+t*(.38f*half+reach)
					             +wave*(1.15f*std::sin(6.283185f*t+float(shape))+.65f*side);
					float extent=2.8f+1.25f*wave;
					const float drift=.55f*std::sin(6.283185f*u+float(shape));
					switch (detail) {
					case Fan:   extent=4.f+2.f*wave; offset=half+extent-1.6f+drift; break;
					case Shoal: extent=4.6f; offset=half+3.8f+drift; break;
					case Oxbow: extent=3.8f; offset=half+6.f+5.f*wave+drift; break;
					case Cut:
						extent=2.7f;
						// The dark lip sits ~0.18 extents inward of the decal centre.
						// Sink that lip into the water fade on sand, leaving the pale rim exposed.
						offset=dry ? .92f*half+.18f*extent+drift*.32f : half+1.6f+drift*.5f;
						break;
					default: break;
					}
					if (!rill) extent*=.80f+.03f*float((site.seed>>17)%11);
					const float texU=(site.seed&1u) ? 1.f-u : u;
					BankRawVertex next[2];
					for (int k=0;k<2;++k) {
						float radius=side*(offset+(2*k-1)*extent);
						P2 p{s.centre.x+radius*s.normal.x,s.centre.y+radius*s.normal.y};
						if (dist2(p)>28.f*28.f || !inGreatWorld(p)) { ok=false; break; }
						p=toSample(p);
						next[k]={p.x,p.y,texU,float(k)};
						runMinX=(std::min)(runMinX,p.x); runMaxX=(std::max)(runMaxX,p.x);
						runMinY=(std::min)(runMinY,p.y); runMaxY=(std::max)(runMaxY,p.y);
					}
					if (!ok) break;
					if (j>a) {
						// Reject a folded strip as a whole, never leave half a bar.
						auto area=[](BankRawVertex p,BankRawVertex q,BankRawVertex r) {
							return (q.x-p.x)*(r.y-p.y)-(q.y-p.y)*(r.x-p.x);
						};
						if (area(prev[0],prev[1],next[1])*side>=-1e-5f ||
						    area(prev[0],next[1],next[0])*side>=-1e-5f) { ok=false; break; }
						raw.insert(raw.end(),{prev[0],prev[1],next[1],prev[0],next[1],next[0]});
					}
					prev[0]=next[0]; prev[1]=next[1];
				}
				if (!ok) raw.clear();
				else if (rill) placed.push_back(site.p);
				flush();
			}
		}
	}
}

// Compatibility entry point: solve a plan when the caller has no shared one.
inline void BuildBankDecals(const SrvFeed::PlotRecord* recs, size_t n, uint32_t w, uint32_t h,
                            const c5r::heightfield::HeightGrid& g, c5r::decal::DecalSet& out,
                            std::vector<MouthSample>* mouths = nullptr)
{
	RiverPlan plan;
	BuildRiverPlan(recs, n, w, h, g, plan, false);
	BuildBankDecals(plan, recs, n, w, h, g, out, mouths);
}

inline std::string LowerCopy(const std::string& s)
{
	std::string r = s;
	for (char& c : r)
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	return r;
}

inline bool TileSpan(float lo, float hi, uint32_t count, uint32_t& a, uint32_t& b)
{
	const double t0 = std::floor(static_cast<double>(lo) / c5r::decal::kTileSamples);
	const double t1 = std::floor(static_cast<double>(hi) / c5r::decal::kTileSamples);
	if (count == 0 || t1 < 0 || t0 > static_cast<double>(count) - 1 || t1 < t0) return false;
	a = static_cast<uint32_t>((std::max)(0.0, t0));
	b = static_cast<uint32_t>((std::min)(static_cast<double>(count) - 1, t1));
	return true;
}

// Decal bounds and docks are in height-field samples. Use the same
// wrapped world metric as the water mesh, including the shorter Y step.
inline bool NearStockDock(float x,float y,const std::vector<P2>& docks,
                          const c5r::heightfield::HeightGrid* grid)
{
	const float sx=grid ? grid->sx : 1.f, sy=grid ? grid->sy : 1.f;
	const float period=grid && grid->wrapX ? c5r::arc::worldWidth(*grid) : 0.f;
	for (const auto& dock : docks) {
		float dx=(x-dock.x)*sx;
		if (period>0) dx-=period*std::round(dx/period);
		const float dy=(y-dock.y)*sy;
		if (dx*dx+dy*dy<=30.f*30.f) return true;
	}
	return false;
}

// Merges the bank decals into the set the residency already uses (the tap's set,
// after the server's own farm/forest/road additions).  The existing decals and
// the walk order are preserved; the new decals are appended as the newest ones
// in their cells.  Returns false and leaves out untouched on a malformed input.
inline bool MergeBankDecals(const std::shared_ptr<const c5r::decal::DecalSet>& tap,
                            const std::shared_ptr<const c5r::decal::DecalSet>& bank,
                            std::shared_ptr<const c5r::decal::DecalSet>& out,
                            const std::vector<P2>* stockDocks = nullptr,
                            const std::vector<MouthSample>* mouths = nullptr,
                            const c5r::heightfield::HeightGrid* grid = nullptr,
                            std::vector<c5r::decal::DecalRect>* affected = nullptr)
{
	out = tap;
	std::vector<c5r::decal::DecalRect> rects;
	auto mark=[&](const c5r::decal::Decal& d) {
		if (!affected) return;
		c5r::decal::DecalRect r;
		memcpy(r.v,d.rect,sizeof r.v);
		rects.push_back(r);
	};
	if (affected) affected->clear();
	if (!tap || !bank) return true;
	if (bank->decals.empty() && (!stockDocks || stockDocks->empty()) && (!mouths || mouths->empty())) return true;
	if (!bank->decals.empty() && (bank->vertices.empty() || bank->textures.empty())) return false;
	const float* world = tap->worldRect;
	if (!(world[2] > world[0] && world[3] > world[1])) return false;

	std::shared_ptr<c5r::decal::DecalSet> m = std::make_shared<c5r::decal::DecalSet>();
	m->generation = tap->generation;
	m->loadSeq = tap->loadSeq;
	memcpy(m->worldRect, tap->worldRect, sizeof m->worldRect);
	m->textures = tap->textures;
	m->vertices = tap->vertices;
	m->decals = tap->decals;
	m->areaTilesX = tap->areaTilesX;
	m->areaTilesY = tap->areaTilesY;
	m->areaChanged = tap->areaChanged;

	std::vector<uint32_t> texMap(bank->textures.size(), c5r::decal::kNoTexture);
	for (size_t t = 0; t < bank->textures.size(); ++t) {
		const std::string want = LowerCopy(bank->textures[t]);
		for (size_t k = 0; k < m->textures.size(); ++k)
			if (LowerCopy(m->textures[k]) == want) { texMap[t] = static_cast<uint32_t>(k); break; }
		if (texMap[t] == c5r::decal::kNoTexture) {
			texMap[t] = static_cast<uint32_t>(m->textures.size());
			m->textures.push_back(bank->textures[t]);
		}
	}
	const uint32_t base = static_cast<uint32_t>(m->vertices.size());
	for (const c5r::decal::Decal& sd : bank->decals) {
		if (!sd.vertexCount || sd.vertexCount % 3 ||
		    static_cast<uint64_t>(sd.firstVertex) + sd.vertexCount > bank->vertices.size())
			return false;
		for (int t = 0; t < 3; ++t)
			if (sd.texture[t] != c5r::decal::kNoTexture && sd.texture[t] >= texMap.size())
				return false;
		mark(sd);
		const float* r = sd.rect;
		if (!(r[0] < r[2] && r[1] < r[3]) || r[0] < world[0] || r[1] < world[1] ||
		    r[2] > world[2] || r[3] > world[3])
			return false;
	}

	const bool walk = c5r::decal::hasWalk(*tap);
	if (walk) {
		m->walk.origin[0] = tap->walk.origin[0];
		m->walk.origin[1] = tap->walk.origin[1];
		m->walk.inverse[0] = tap->walk.inverse[0];
		m->walk.inverse[1] = tap->walk.inverse[1];
		m->walk.cols = tap->walk.cols;
		m->walk.rows = tap->walk.rows;
		m->walk.cell = tap->walk.cell;
		m->walk.rank = tap->walk.rank;
		m->walk.point = tap->walk.point;
	}
	const uint32_t nk = static_cast<uint32_t>(tap->decals.size());
	const uint32_t cells = walk ? m->walk.cols * m->walk.rows : 0;
	std::vector<uint32_t> inCell(cells, 0);
	std::vector<uint32_t> seq;     // 1-based per new decal in its cell; 0 for large
	std::vector<uint32_t> newCell; // valid when walk
	uint32_t keptLarge = 0;
	if (walk)
		for (uint32_t i = 0; i < nk; ++i)
			if (m->walk.cell[i] == c5r::decal::kWalkLarge) ++keptLarge;
	uint32_t newLarge = 0;
	uint32_t order = 0;
	for (const c5r::decal::Decal& td : tap->decals)
		order = (std::max)(order, td.listOrder + 1);
	for (const c5r::decal::Decal& sd : bank->decals) {
		c5r::decal::Decal d = sd;
		for (int t = 0; t < 3; ++t)
			if (d.texture[t] != c5r::decal::kNoTexture) d.texture[t] = texMap[d.texture[t]];
		d.firstVertex = base + d.firstVertex;
		d.listOrder = order++;
		d.hash = 0;
		m->decals.push_back(d);
		if (walk) {
			const float px = (d.rect[0] + d.rect[2]) * 0.5f;
			const float py = (d.rect[1] + d.rect[3]) * 0.5f;
			m->walk.point.push_back(px);
			m->walk.point.push_back(py);
			if (d.rect[2] - d.rect[0] > c5r::decal::kLargeDecal ||
			    d.rect[3] - d.rect[1] > c5r::decal::kLargeDecal) {
				m->walk.cell.push_back(c5r::decal::kWalkLarge);
				m->walk.rank.push_back(keptLarge + newLarge++);
				newCell.push_back(c5r::decal::kWalkLarge);
				seq.push_back(0);
			} else {
				auto axisCell = [](float v, float origin, float inv, uint32_t count) {
					int c = static_cast<int>(std::floor((v - origin) * inv));
					if (c < 0) c = 0;
					if (c >= static_cast<int>(count)) c = static_cast<int>(count) - 1;
					return static_cast<uint32_t>(c);
				};
				const uint32_t cx = axisCell(px, m->walk.origin[0], m->walk.inverse[0], m->walk.cols);
				const uint32_t cy = axisCell(py, m->walk.origin[1], m->walk.inverse[1], m->walk.rows);
				const uint32_t c = cy * m->walk.cols + cx;
				m->walk.cell.push_back(c);
				m->walk.rank.push_back(0);
				newCell.push_back(c);
				seq.push_back(++inCell[c]);
			}
		}
		if (m->areaTilesX && m->areaTilesY &&
		    m->areaChanged.size() == static_cast<size_t>(m->areaTilesX) * m->areaTilesY) {
			uint32_t x0, x1, y0, y1;
			if (TileSpan(d.rect[0], d.rect[2], m->areaTilesX, x0, x1) &&
			    TileSpan(d.rect[1], d.rect[3], m->areaTilesY, y0, y1))
				for (uint32_t y = y0; y <= y1; ++y)
					for (uint32_t x = x0; x <= x1; ++x)
						m->areaChanged[static_cast<size_t>(y) * m->areaTilesX + x] = 1;
		}
	}
	if (walk) {
		for (uint32_t i = 0; i < nk; ++i)
			if (m->walk.cell[i] != c5r::decal::kWalkLarge)
				m->walk.rank[i] += inCell[m->walk.cell[i]];
		const uint32_t newCount = static_cast<uint32_t>(seq.size());
		for (uint32_t k = 0; k < newCount; ++k) {
			const uint32_t j = nk + k;
			if (newCell[k] != c5r::decal::kWalkLarge)
				m->walk.rank[j] = inCell[newCell[k]] - seq[k];
		}
	}
	m->vertices.insert(m->vertices.end(), bank->vertices.begin(), bank->vertices.end());
	// Keep the tap's spatial index intact. Collapse only shore triangles
	// centred inside a river outlet, leaving the rest of the beach in place.
	if (mouths && !mouths->empty() && grid) {
		const float period = grid->wrapX ? c5r::arc::worldWidth(*grid) : 0.0f;
		for (const auto& d : tap->decals) {
			if (d.texture[0] >= tap->textures.size() || d.vertexCount % 3 ||
			    uint64_t(d.firstVertex) + d.vertexCount > tap->vertices.size()) continue;
			const auto name = LowerCopy(tap->textures[d.texture[0]]);
			if (name.find("coast") == std::string::npos && name.find("shore") == std::string::npos &&
			    name.find("beach") == std::string::npos) continue;
			bool clipped=false;
			for (uint32_t j = 0; j < d.vertexCount; j += 3) {
				auto* v = m->vertices.data() + d.firstVertex + j;
				float u = 0, t = 0;
				for (int k = 0; k < 3; ++k) {
					u += c5r::bake::halfToFloat(v[k].px);
					t += c5r::bake::halfToFloat(v[k].py);
				}
				const float x = (d.rect[0] + (d.rect[2]-d.rect[0])*u/3) * grid->sx - grid->ox;
				const float y = (d.rect[1] + (d.rect[3]-d.rect[1])*t/3) * grid->sy - grid->oy;
				for (const auto& mth : *mouths) {
					float dx = x - mth[0];
					if (period > 0) dx -= period * std::round(dx/period);
					const float dy = y - mth[1];
					if (dx*dx + dy*dy < mth[2]*mth[2]) { v[1] = v[2] = v[0]; clipped=true; break; }
				}
			}
			if (clipped) mark(d);
		}
	}
	// A blank specular texture is not a transparent diffuse map. Discard
	// matched endcap triangles exactly as for shore triangles above, keeping
	// decal indices stable for the native walk.
	if (stockDocks && !stockDocks->empty()) {
		// Only the stock ENDCAP decal (the brown triangle at the dead end of the
		// thin river) is hidden near a dock. The stock riverbank strips along the
		// thin river stay: the transition bank decals of the connector start with
		// the same riverbank look and blend into the lake-shore look.
		for (uint32_t i = 0; i < nk; ++i) {
			c5r::decal::Decal& d = m->decals[i];
			if (d.texture[0] == c5r::decal::kNoTexture || d.texture[0] >= m->textures.size()) continue;
			const std::string nm = LowerCopy(m->textures[d.texture[0]]);
			if (nm.find("endcap") == std::string::npos || nm.find("riverbank") == std::string::npos) continue;
			const float cx = (d.rect[0] + d.rect[2]) * 0.5f, cy = (d.rect[1] + d.rect[3]) * 0.5f;
			if (!NearStockDock(cx,cy,*stockDocks,grid)) continue;
			if (!d.vertexCount || d.vertexCount%3 || uint64_t(d.firstVertex)+d.vertexCount>tap->vertices.size()) continue;
			mark(d);
			for (uint32_t j=0; j<d.vertexCount; j+=3) {
				auto* v=m->vertices.data()+d.firstVertex+j;
				v[1]=v[2]=v[0];
			}
		}
	}
	c5r::decal::buildIndex(*m);
	if (walk && !c5r::decal::hasWalk(*m)) return false;
	if (affected) affected->swap(rects);
	out = m;
	return true;
}

}} // namespace srvrender::greatriver
