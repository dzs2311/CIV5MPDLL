#pragma once
// Runtime local weld: merge the generated Great River stems with the EXE's
// tapped thin-river mesh into ONE mesh. Ported from tools/greatriverlab/
// fullmap_rivers.py (which was validated on the real map snapshot):
//   - each Great River stem starts at its first normal-spacing station mcut
//     (the leafExtension hairpin prefix is dropped)
//   - the stock strip whose dock end is nearest the main source is welded to it:
//     stock dock-side stations 0..k-1 (including the dead-end flare) are dropped
//     * gap <= 3.5 units: point-to-point, stock ring k vertices = main ring mcut
//       vertices (same indices, no bridge)
//     * larger gap: a low-density bridge (one ring per ~1.65 units along a cubic
//       centreline) tapering from main ring width to stock ring width; its end
//       rings ARE the shared main and stock rings
//   - every other stock strip is kept verbatim. Output is one vertex/index buffer.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace srvrender { namespace greatriver {

namespace weld {
struct Vtx { std::array<float, 8> a; };
inline float vnorm(const Vtx& v) { return std::sqrt(v.a[0]*v.a[0] + v.a[1]*v.a[1]); }
inline float dist2d(const Vtx& a, const Vtx& b) { const float dx=a.a[0]-b.a[0], dy=a.a[1]-b.a[1]; return std::sqrt(dx*dx+dy*dy); }
inline void lerpVtx(const Vtx& a, const Vtx& b, float t, Vtx& o) {
	for (int k = 0; k < 8; ++k) o.a[k] = a.a[k] + (b.a[k] - a.a[k]) * t;
}
struct Ring { Vtx L, R; };
struct Builder {
	std::vector<Vtx> v; std::vector<uint32_t> idx;
	uint32_t add(const Vtx& x) { v.push_back(x); return static_cast<uint32_t>(v.size() - 1); }
	void tri(uint32_t a, uint32_t b, uint32_t c) { idx.push_back(a); idx.push_back(b); idx.push_back(c); }
};
} // namespace weld

inline bool BuildWeldedRiverMesh(const c5r::water::Mesh& gen, const std::vector<uint32_t>& mainStations,
                                 const c5r::water::Mesh& stockRaw, c5r::water::Mesh& out, std::string* why = nullptr,
                                 std::vector<int>* mainStarts = nullptr)
{
	using namespace weld;
	out = c5r::water::Mesh();
	if (gen.vb.empty() || gen.stride != 32 || mainStations.empty()) return false;
	if (stockRaw.vb.empty() || stockRaw.stride != 32) return false;
	const float* gv = reinterpret_cast<const float*>(gen.vb.data());
	const size_t genVerts = gen.vb.size() / 32;
	auto gvert = [&](size_t i) { Vtx x; std::memcpy(x.a.data(), gv + i * 8, 32); return x; };
	const float* sv = reinterpret_cast<const float*>(stockRaw.vb.data());
	const size_t stockVerts = stockRaw.vb.size() / 32;
	auto svert = [&](size_t i) { Vtx x; std::memcpy(x.a.data(), sv + i * 8, 32); return x; };

	// 1. main ribbons from the generated mesh (AppendRibbon: 6 vertices per segment,
	//    [L_i,R_i,R_i+1, L_i,R_i+1,L_i+1])
	std::vector<std::vector<Ring>> mains;
	size_t base = 0;
	for (uint32_t S : mainStations) {
		if (S < 2) continue;
		std::vector<Ring> rings(S);
		for (uint32_t j = 0; j + 1 < S; ++j) {
			const size_t b = base + static_cast<size_t>(j) * 6;
			if (b + 5 >= genVerts) break;
			if (j == 0) { rings[0].L = gvert(b); rings[0].R = gvert(b + 1); }
			rings[j + 1].R = gvert(b + 2);
			rings[j + 1].L = gvert(b + 5);
		}
		base += static_cast<size_t>(S - 1) * 6;
		mains.push_back(std::move(rings));
	}
	if (mains.empty()) return false;

	// 2. stock strips (station pairs; a new strip starts when u1 decreases)
	std::vector<std::vector<Ring>> stock;
	{
		std::vector<Ring> cur; float prevU1 = -1.0f;
		for (size_t i = 0; i + 1 < stockVerts; i += 2) {
			Ring r; r.L = svert(i); r.R = svert(i + 1);
			const float u1 = r.L.a[5];
			if (!cur.empty() && u1 <= prevU1 - 1e-6f) { stock.push_back(std::move(cur)); cur.clear(); }
			cur.push_back(r); prevU1 = u1;
		}
		if (!cur.empty()) stock.push_back(std::move(cur));
	}
	if (stock.empty()) return false;
	std::vector<uint8_t> used(stock.size(), 0);
	std::vector<std::string> weldInfo;
	Builder B;
	auto norm2 = [](float x, float y, float& ox, float& oy) { const float l = std::sqrt(x*x + y*y); if (l > 1e-9f) { ox = x / l; oy = y / l; } else { ox = 1; oy = 0; } };

	// 3. emit each main + its welded stock strip
	for (size_t mi = 0; mi < mains.size(); ++mi) {
		const std::vector<Ring>& M = mains[mi];
		const int S = static_cast<int>(M.size());
		if (S < 24) {
			// too short for a source weld: keep it verbatim
			std::vector<uint32_t> li(S), ri(S);
			for (int i = 0; i < S; ++i) { li[i] = B.add(M[i].L); ri[i] = B.add(M[i].R); }
			for (int i = 0; i + 1 < S; ++i) { B.tri(li[i], ri[i], ri[i+1]); B.tri(li[i], ri[i+1], li[i+1]); }
			if (mainStarts) mainStarts->push_back(0);
			continue;
		}
		std::vector<float> cx(S), cy(S), wM(S);
		for (int i = 0; i < S; ++i) { cx[i] = 0.5f*(M[i].L.a[0]+M[i].R.a[0]); cy[i] = 0.5f*(M[i].L.a[1]+M[i].R.a[1]); wM[i] = dist2d(M[i].L, M[i].R); }
		const float mEndX = cx[S-1], mEndY = cy[S-1];
		// candidate main starts: away from the mouth monotonically + normal spacing
		std::vector<int> cand;
		for (int i = 4; i < (std::min)(S - 20, 260); ++i) {
			bool ok = true; float dpl = std::hypot(mEndX - cx[i], mEndY - cy[i]);
			for (int j = 1; j <= 12 && ok; ++j) { const float d2 = std::hypot(mEndX - cx[i+j], mEndY - cy[i+j]); if (d2 >= dpl) ok = false; dpl = d2; }
			for (int j = 0; j < 10 && ok; ++j) if (std::hypot(cx[i+j+1]-cx[i+j], cy[i+j+1]-cy[i+j]) < 1.15f) ok = false;
			if (ok) cand.push_back(i);
		}
		if (cand.empty()) cand.push_back(0);
		// nearest unused stock strip dock end to main start centre
		int bestSi = -1; float bestDd = 120.0f;
		for (size_t si = 0; si < stock.size(); ++si) {
			if (used[si]) continue;
			const auto& st = stock[si]; if (st.size() < 8) continue;
			const float d0 = std::hypot(0.5f*(st.front().L.a[0]+st.front().R.a[0]) - cx[0], 0.5f*(st.front().L.a[1]+st.front().R.a[1]) - cy[0]);
			const float d1 = std::hypot(0.5f*(st.back().L.a[0]+st.back().R.a[0]) - cx[0], 0.5f*(st.back().L.a[1]+st.back().R.a[1]) - cy[0]);
			const float dd = (std::min)(d0, d1);
			if (dd < bestDd) { bestDd = dd; bestSi = static_cast<int>(si); }
		}
		int mcut = 0, kcut = -1;
		if (bestSi >= 0) {
			std::vector<Ring> T = stock[bestSi];
			const float d0 = std::hypot(0.5f*(T.front().L.a[0]+T.front().R.a[0]) - cx[0], 0.5f*(T.front().L.a[1]+T.front().R.a[1]) - cy[0]);
			const float d1 = std::hypot(0.5f*(T.back().L.a[0]+T.back().R.a[0]) - cx[0], 0.5f*(T.back().L.a[1]+T.back().R.a[1]) - cy[0]);
			if (d1 < d0) std::reverse(T.begin(), T.end());
			const int TN = static_cast<int>(T.size());
			float bestScore = 1e30f;
			for (int i : cand) {
				float dMx, dMy; norm2(cx[(std::min)(i + 1, S - 1)] - cx[i], cy[(std::min)(i + 1, S - 1)] - cy[i], dMx, dMy);
				const float wMi = wM[i];
				for (int k = 2; k < TN - 5; ++k) {
					const float wT = dist2d(T[k].L, T[k].R);
					if (wT < 4.5f || wT > 12.5f) continue;
					const float dsx = T[k].L.a[0] + 0.5f*(T[k].R.a[0]-T[k].L.a[0]) - (T[k+1].L.a[0] + 0.5f*(T[k+1].R.a[0]-T[k+1].L.a[0]));
					const float dsy = T[k].L.a[1] + 0.5f*(T[k].R.a[1]-T[k].L.a[1]) - (T[k+1].L.a[1] + 0.5f*(T[k+1].R.a[1]-T[k+1].L.a[1]));
					float dSx, dSy; norm2(dsx, dsy, dSx, dSy);
					const float cosang = dSx * dMx + dSy * dMy;
					const float tcx = 0.5f*(T[k].L.a[0]+T[k].R.a[0]), tcy = 0.5f*(T[k].L.a[1]+T[k].R.a[1]);
					const float chx = tcx - cx[i], chy = tcy - cy[i];
					const float dist = std::sqrt(chx*chx + chy*chy) + 1e-6f;
					// stay near the dock: never cut off a long stretch of the original river
					if (dist > 55.0f || k > 60) continue;
					const float cdx = chx / dist, cdy = chy / dist;
					const float a1 = cdx * (-dMx) + cdy * (-dMy);
					const float tx1 = 0.5f*(T[k+1].L.a[0]+T[k+1].R.a[0]) - tcx, ty1 = 0.5f*(T[k+1].L.a[1]+T[k+1].R.a[1]) - tcy;
					float dUx, dUy; norm2(tx1, ty1, dUx, dUy);
					const float a2 = cdx * dUx + cdy * dUy;
					// Smoothness first: the chord between the two rings must run
					// along both rivers upstream; a gentler taper over a longer
					// stretch (like m0) beats a tight perpendicular elbow (m2).
					const float score = 3.0f*(1.0f-a1) + 3.0f*(1.0f-a2) + 2.0f*(1.0f-cosang) + 0.15f*std::fabs(wMi - wT)
					                    + 0.012f*dist + 0.004f*static_cast<float>(i - cand.front()) + 0.004f*static_cast<float>(k);
					if (score < bestScore) { bestScore = score; mcut = i; kcut = k; }
				}
			}
			if (kcut < 0) bestSi = -1;
		}
		// main stem rings mcut..S-1
		std::vector<uint32_t> mL(S), mR(S);
		for (int i = mcut; i < S; ++i) { mL[i] = B.add(M[i].L); mR[i] = B.add(M[i].R); }
		for (int i = mcut; i + 1 < S; ++i) { B.tri(mL[i], mR[i], mR[i+1]); B.tri(mL[i], mR[i+1], mL[i+1]); }
		if (bestSi < 0) { if (mainStarts) mainStarts->push_back(mcut); continue; }
		used[bestSi] = 1;
		if (mainStarts) mainStarts->push_back(mcut);
		std::vector<Ring> T = stock[bestSi];
		{
			const float d0 = std::hypot(0.5f*(T.front().L.a[0]+T.front().R.a[0]) - cx[0], 0.5f*(T.front().L.a[1]+T.front().R.a[1]) - cy[0]);
			const float d1 = std::hypot(0.5f*(T.back().L.a[0]+T.back().R.a[0]) - cx[0], 0.5f*(T.back().L.a[1]+T.back().R.a[1]) - cy[0]);
			if (d1 < d0) std::reverse(T.begin(), T.end());
		}
		const int TN = static_cast<int>(T.size());
		const float P0x = cx[mcut], P0y = cy[mcut];
		const float P1x = 0.5f*(T[kcut].L.a[0]+T[kcut].R.a[0]), P1y = 0.5f*(T[kcut].L.a[1]+T[kcut].R.a[1]);
		const float D = std::hypot(P1x - P0x, P1y - P0y);
		const bool direct = dist2d(M[mcut].L, T[kcut].L) + dist2d(M[mcut].R, T[kcut].R) <= dist2d(M[mcut].L, T[kcut].R) + dist2d(M[mcut].R, T[kcut].L);
		{
			char buf[160];
			std::snprintf(buf, sizeof buf, "main%d start=%d(w%.1f) stock%d k=%d(w%.1f) gap=%.1f %s", static_cast<int>(mi), mcut,
			              dist2d(M[mcut].L, M[mcut].R), bestSi, kcut, dist2d(T[kcut].L, T[kcut].R), D, direct ? "direct" : "bridge");
			weldInfo.push_back(buf);
		}
		// shared indices for stock ring k (the weld seam)
		uint32_t sLk = 0, sRk = 0;
		if (D <= 5.0f) {
			// POINT-TO-POINT: stock ring k vertices ARE the main ring mcut vertices
			if (direct) { sLk = mL[mcut]; sRk = mR[mcut]; }
			else { sLk = mR[mcut]; sRk = mL[mcut]; }
		} else {
			// bridge: rings between main ring mcut and stock ring k
			const int Nseg = (std::max)(1, static_cast<int>(std::ceil(D / 1.65f)));
			float dMx, dMy; norm2(cx[mcut] - cx[(std::min)(mcut + 1, S - 1)], cy[mcut] - cy[(std::min)(mcut + 1, S - 1)], dMx, dMy);
			const float upx = 0.5f*(T[(std::min)(kcut + 1, TN - 1)].L.a[0]+T[(std::min)(kcut + 1, TN - 1)].R.a[0]) - P1x;
			const float upy = 0.5f*(T[(std::min)(kcut + 1, TN - 1)].L.a[1]+T[(std::min)(kcut + 1, TN - 1)].R.a[1]) - P1y;
			float dUx, dUy; norm2((std::min)(kcut + 1, TN - 1) > kcut ? upx : -dMx, (std::min)(kcut + 1, TN - 1) > kcut ? upy : -dMy, dUx, dUy);
			float n0x = -dMy, n0y = dMx;
			{
				const float mlx = M[mcut].L.a[0]-P0x, mly = M[mcut].L.a[1]-P0y;
				if (n0x*mlx + n0y*mly < 0) { n0x = -n0x; n0y = -n0y; }
			}
			float n1x = -dUy, n1y = dUx;
			if (n1x*n0x + n1y*n0y < 0) { n1x = -n1x; n1y = -n1y; }
			const float tx = T[kcut].L.a[0]-P1x, ty = T[kcut].L.a[1]-P1y;
			const bool targetL_is_L = (n1x*tx + n1y*ty) >= 0;
			const Vtx& tgtL = targetL_is_L ? T[kcut].L : T[kcut].R;
			const Vtx& tgtR = targetL_is_L ? T[kcut].R : T[kcut].L;
			const float hL0 = dist2d(M[mcut].L, Vtx{{P0x,P0y,0,0,0,0,0,0}}), hR0 = dist2d(M[mcut].R, Vtx{{P0x,P0y,0,0,0,0,0,0}});
			const float hL1 = dist2d(tgtL, Vtx{{P1x,P1y,0,0,0,0,0,0}}), hR1 = dist2d(tgtR, Vtx{{P1x,P1y,0,0,0,0,0,0}});
			const float Q0x = P0x + dMx * D / 3.0f, Q0y = P0y + dMy * D / 3.0f;
			const float Q1x = P1x - dUx * D / 3.0f, Q1y = P1y - dUy * D / 3.0f;
			const float ang0 = std::atan2(n0y, n0x), ang1 = std::atan2(n1y, n1x);
			float da = ang1 - ang0; while (da > 3.14159265f) da -= 6.2831853f; while (da < -3.14159265f) da += 6.2831853f;
			uint32_t prevL = mL[mcut], prevR = mR[mcut];
			for (int j = 1; j <= Nseg; ++j) {
				uint32_t curL, curR;
				if (j == Nseg) {
					const uint32_t tL = B.add(tgtL), tR = B.add(tgtR);
					// map back to original stock L/R indices for the stock triangles
					if (targetL_is_L) { sLk = tL; sRk = tR; } else { sLk = tR; sRk = tL; }
					curL = tL; curR = tR;
				} else {
					const float t = static_cast<float>(j) / static_cast<float>(Nseg); const float u = 1.0f - t;
					const float ts = t*t*(3.0f-2.0f*t);
					Vtx vl, vr;
					lerpVtx(M[mcut].L, tgtL, ts, vl); lerpVtx(M[mcut].R, tgtR, ts, vr);
					const float bx = u*u*u*P0x + 3*u*u*t*Q0x + 3*u*t*t*Q1x + t*t*t*P1x;
					const float by = u*u*u*P0y + 3*u*u*t*Q0y + 3*u*t*t*Q1y + t*t*t*P1y;
					float dbx = 3*u*u*(Q0x-P0x) + 6*u*t*(Q1x-Q0x) + 3*t*t*(P1x-Q1x);
					float dby = 3*u*u*(Q0y-P0y) + 6*u*t*(Q1y-Q0y) + 3*t*t*(P1y-Q1y);
					const float ll = std::sqrt(dbx*dbx + dby*dby); if (ll > 1e-9f) { dbx /= ll; dby /= ll; }
					float nx = -dby, ny = dbx;
					const float want = ang0 + da * t;
					if (std::cos(std::atan2(ny, nx) - want) < 0) { nx = -nx; ny = -ny; }
					const float hL = hL0 + (hL1 - hL0) * t, hR = hR0 + (hR1 - hR0) * t;
					vl.a[0] = bx + nx * hL; vl.a[1] = by + ny * hL;
					vr.a[0] = bx - nx * hR; vr.a[1] = by - ny * hR;
					curL = B.add(vl); curR = B.add(vr);
				}
				B.tri(prevL, prevR, curR); B.tri(prevL, curR, curL);
				prevL = curL; prevR = curR;
			}
		}
		// stock strip triangles from ring kcut onward (ring kcut uses shared sLk/sRk)
		// Keep the discarded dock-side stations 0..k-1 as a narrowed cover strip: the
		// original terrain there is a real river-bed valley and removing the stock
		// mesh exposed it as green patches in game. Their width is capped to the body
		// width and they share ring kcut with the weld, so the valley stays covered.
		{
			const float wK = dist2d(T[kcut].L, T[kcut].R);
			const float capHalf = (std::max)(wK, 8.0f) * 0.5f;
			std::vector<uint32_t> pL(kcut), pR(kcut);
			for (int i = 0; i < kcut; ++i) {
				const float ccx = 0.5f * (T[i].L.a[0] + T[i].R.a[0]), ccy = 0.5f * (T[i].L.a[1] + T[i].R.a[1]);
				const float h = 0.5f * dist2d(T[i].L, T[i].R);
				const float f = (h > capHalf && h > 1e-6f) ? capHalf / h : 1.0f;
				Vtx nl = T[i].L, nr = T[i].R;
				nl.a[0] = ccx + (nl.a[0] - ccx) * f; nl.a[1] = ccy + (nl.a[1] - ccy) * f;
				nr.a[0] = ccx + (nr.a[0] - ccx) * f; nr.a[1] = ccy + (nr.a[1] - ccy) * f;
				pL[i] = B.add(nl); pR[i] = B.add(nr);
			}
			for (int i = 0; i < kcut; ++i) {
				const uint32_t nL = (i + 1 < kcut) ? pL[i + 1] : sLk;
				const uint32_t nR = (i + 1 < kcut) ? pR[i + 1] : sRk;
				B.tri(pL[i], nL, nR); B.tri(pL[i], nR, pR[i]);
			}
		}
		uint32_t prevL = sLk, prevR = sRk;
		for (int i = kcut + 1; i < TN; ++i) {
			const uint32_t curL = B.add(T[i].L), curR = B.add(T[i].R);
			B.tri(prevL, curL, curR); B.tri(prevL, curR, prevR);
			prevL = curL; prevR = curR;
		}
	}
	// 4. every unused stock strip verbatim
	for (size_t si = 0; si < stock.size(); ++si) {
		if (used[si]) continue;
		const auto& T = stock[si]; if (T.size() < 2) continue;
		uint32_t prevL = B.add(T[0].L), prevR = B.add(T[0].R);
		for (size_t i = 1; i < T.size(); ++i) {
			const uint32_t curL = B.add(T[i].L), curR = B.add(T[i].R);
			B.tri(prevL, curL, curR); B.tri(prevL, curR, prevR);
			prevL = curL; prevR = curR;
		}
	}
	if (B.idx.empty()) return false;
	out.stride = 32;
	out.indexFormat = DXGI_FORMAT_R32_UINT;
	out.vb.resize(B.v.size() * 32);
	std::memcpy(out.vb.data(), B.v.data(), out.vb.size());
	out.ib.resize(B.idx.size() * 4);
	std::memcpy(out.ib.data(), B.idx.data(), out.ib.size());
	c5r::water::Mesh::Draw d;
	d.topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
	d.indexCount = static_cast<uint32_t>(B.idx.size());
	d.pass = 4;
	out.draws.push_back(d);
	if (why) *why = "welded mesh: " + std::to_string(B.idx.size() / 3) + " triangles, " + std::to_string(B.v.size()) + " vertices";
	if (why) {
		for (size_t k = 0; k < weldInfo.size(); ++k) *why += (k ? "; " : " | ") + weldInfo[k];
	}
	return true;
}

}} // namespace srvrender::greatriver
