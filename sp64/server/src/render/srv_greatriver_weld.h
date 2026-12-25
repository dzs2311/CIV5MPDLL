#pragma once
// Runtime local weld: merge the generated Great River stems with the EXE's
// tapped thin-river mesh into ONE mesh. Ported from tools/greatriverlab/
// fullmap_rivers.py (source weld) and local_weld_preview.py (tributary weld):
//   - each Great River stem starts at its first normal-spacing station mcut
//     (the leafExtension hairpin prefix is dropped)
//   - SOURCE: the stock strip whose dock end is nearest the main source is welded
//     to main ring mcut: gap <= 5 -> point-to-point (stock ring k = main ring
//     vertices, same indices); otherwise a low-density bridge (one ring per ~1.65
//     units) whose end rings ARE the shared main and stock rings
//   - TRIBUTARY: a surviving thin river that meets the chain mid-way arrives as a
//     connector (start = its dock, end = attach point on the main centreline). The
//     nearest unused stock strip is welded to the main's bank on its side: a window
//     of main bank triangles is removed, a fan patch (using main's own vertices)
//     fills the hole, and the stock ring k is joined to the window chord A-B
//     (point-to-point when close, else a short bridge); stock stations 0..k-1 (the
//     dead-end flare) are dropped
//   - every other stock strip is kept verbatim. Output is one vertex/index buffer.
#include <algorithm>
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
inline float dist2d(const Vtx& a, const Vtx& b) { const float dx=a.a[0]-b.a[0], dy=a.a[1]-b.a[1]; return std::sqrt(dx*dx+dy*dy); }
inline void lerpVtx(const Vtx& a, const Vtx& b, float t, Vtx& o) {
	for (int k = 0; k < 8; ++k) o.a[k] = a.a[k] + (b.a[k] - a.a[k]) * t;
}
inline Vtx lerpV(const Vtx& a, const Vtx& b, float t) { Vtx o; lerpVtx(a, b, t, o); return o; }
struct Ring { Vtx L, R; };
struct Builder {
	std::vector<Vtx> v; std::vector<uint32_t> idx;
	uint32_t add(const Vtx& x) { v.push_back(x); return static_cast<uint32_t>(v.size() - 1); }
	void tri(uint32_t a, uint32_t b, uint32_t c) { idx.push_back(a); idx.push_back(b); idx.push_back(c); }
};
inline void norm2(float x, float y, float& ox, float& oy) { const float l = std::sqrt(x*x + y*y); if (l > 1e-9f) { ox = x / l; oy = y / l; } else { ox = 1; oy = 0; } }
} // namespace weld

// One surviving thin-river tributary connector: start = its dock in the thin river
// (where the generated connector begins), end = attach point on the main centreline.
struct RiverConnector { float sx = 0, sy = 0, ex = 0, ey = 0; };

inline bool BuildWeldedRiverMesh(const c5r::water::Mesh& gen, const std::vector<uint32_t>& mainStations,
                                 const c5r::water::Mesh& stockRaw, c5r::water::Mesh& out, std::string* why = nullptr,
                                 std::vector<int>* mainStarts = nullptr,
                                 const std::vector<RiverConnector>* connectors = nullptr)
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

	// centreline helper
	auto ringCx = [](const Ring& r) { return 0.5f * (r.L.a[0] + r.R.a[0]); };
	auto ringCy = [](const Ring& r) { return 0.5f * (r.L.a[1] + r.R.a[1]); };
	auto ringW = [](const Ring& r) { return dist2d(r.L, r.R); };

	// ---- plan: source weld per main + tributary windows ----
	struct Window { int side; int m0, m1; int stockSi; int kcut; bool flip; };
	struct MainPlan { int mcut = 0; int stockSi = -1; int kcut = -1; bool stockFlipped = false; std::vector<Window> windows; };
	std::vector<MainPlan> plans(mains.size());
	std::vector<std::vector<float>> mcx(mains.size()), mcy(mains.size());
	for (size_t mi = 0; mi < mains.size(); ++mi) {
		const auto& M = mains[mi]; const int S = static_cast<int>(M.size());
		mcx[mi].resize(S); mcy[mi].resize(S);
		for (int i = 0; i < S; ++i) { mcx[mi][i] = ringCx(M[i]); mcy[mi][i] = ringCy(M[i]); }
	}
	// source weld plans
	for (size_t mi = 0; mi < mains.size(); ++mi) {
		const auto& M = mains[mi]; const int S = static_cast<int>(M.size());
		MainPlan& pl = plans[mi];
		if (S < 24) continue;
		const float mEndX = mcx[mi][S-1], mEndY = mcy[mi][S-1];
		std::vector<int> cand;
		for (int i = 4; i < (std::min)(S - 20, 260); ++i) {
			bool ok = true; float dpl = std::hypot(mEndX - mcx[mi][i], mEndY - mcy[mi][i]);
			for (int j = 1; j <= 12 && ok; ++j) { const float d2 = std::hypot(mEndX - mcx[mi][i+j], mEndY - mcy[mi][i+j]); if (d2 >= dpl) ok = false; dpl = d2; }
			for (int j = 0; j < 10 && ok; ++j) if (std::hypot(mcx[mi][i+j+1]-mcx[mi][i+j], mcy[mi][i+j+1]-mcy[mi][i+j]) < 1.15f) ok = false;
			if (ok) cand.push_back(i);
		}
		if (cand.empty()) cand.push_back(0);
		int bestSi = -1; float bestDd = 120.0f;
		for (size_t si = 0; si < stock.size(); ++si) {
			if (used[si]) continue;
			const auto& st = stock[si]; if (st.size() < 8) continue;
			const float d0 = std::hypot(ringCx(st.front()) - mcx[mi][0], ringCy(st.front()) - mcy[mi][0]);
			const float d1 = std::hypot(ringCx(st.back()) - mcx[mi][0], ringCy(st.back()) - mcy[mi][0]);
			const float dd = (std::min)(d0, d1);
			if (dd < bestDd) { bestDd = dd; bestSi = static_cast<int>(si); }
		}
		int mcut = 0, kcut = -1;
		if (bestSi >= 0) {
			const auto& T0 = stock[bestSi];
			const bool flip = std::hypot(ringCx(T0.back()) - mcx[mi][0], ringCy(T0.back()) - mcy[mi][0]) < std::hypot(ringCx(T0.front()) - mcx[mi][0], ringCy(T0.front()) - mcy[mi][0]);
			const int TN = static_cast<int>(T0.size());
			auto Tat = [&](int idx) -> const Ring& { return flip ? T0[TN - 1 - idx] : T0[idx]; };
			float bestScore = 1e30f;
			for (int i : cand) {
				float dMx, dMy; norm2(mcx[mi][(std::min)(i + 1, S - 1)] - mcx[mi][i], mcy[mi][(std::min)(i + 1, S - 1)] - mcy[mi][i], dMx, dMy);
				const float wMi = ringW(M[i]);
				for (int k = 2; k < TN - 5; ++k) {
					const Ring& tk = Tat(k);
					const float wT = ringW(tk);
					if (wT < 4.5f || wT > 12.5f) continue;
					const Ring& tk1 = Tat((std::min)(k + 1, TN - 1));
					float dSx, dSy; norm2(ringCx(tk) - ringCx(tk1), ringCy(tk) - ringCy(tk1), dSx, dSy);
					const float cosang = dSx * dMx + dSy * dMy;
					const float chx = ringCx(tk) - mcx[mi][i], chy = ringCy(tk) - mcy[mi][i];
					const float dist = std::sqrt(chx*chx + chy*chy) + 1e-6f;
					if (dist > 55.0f || k > 60) continue;
					const float cdx = chx / dist, cdy = chy / dist;
					const float a1 = cdx * (-dMx) + cdy * (-dMy);
					float dUx, dUy; norm2(ringCx(tk1) - ringCx(tk), ringCy(tk1) - ringCy(tk), dUx, dUy);
					const float a2 = cdx * dUx + cdy * dUy;
					const float score = 3.0f*(1.0f-a1) + 3.0f*(1.0f-a2) + 2.0f*(1.0f-cosang) + 0.15f*std::fabs(wMi - wT)
					                    + 0.012f*dist + 0.004f*static_cast<float>(i - cand.front()) + 0.004f*static_cast<float>(k);
					if (score < bestScore) { bestScore = score; mcut = i; kcut = k; }
				}
			}
			if (kcut >= 0) { pl.stockSi = bestSi; pl.kcut = kcut; pl.stockFlipped = flip; used[bestSi] = 1; }
		}
		pl.mcut = mcut;
	}

	// tributary weld plans: attach each connector to the main whose centreline end
	// point is nearest; choose a main bank window on the tributary's side.
	if (connectors) {
		for (const RiverConnector& c : *connectors) {
			// nearest main to the attach point (ex,ey) and the nearest ring on it
			int bm = -1, bRing = 0; float bD = 1e30f;
			for (size_t mi = 0; mi < mains.size(); ++mi) {
				const int S = static_cast<int>(mains[mi].size());
				for (int i = plans[mi].mcut; i < S; ++i) {
					const float d2 = std::hypot(mcx[mi][i] - c.ex, mcy[mi][i] - c.ey);
					if (d2 < bD) { bD = d2; bm = static_cast<int>(mi); bRing = i; }
				}
			}
			if (bm < 0 || bD > 60.0f) continue;
			// nearest unused stock strip dock end to the connector start
			int bsi = -1; float bDd = 140.0f; bool flip = false;
			for (size_t si = 0; si < stock.size(); ++si) {
				if (used[si]) continue;
				const auto& st = stock[si]; if (st.size() < 8) continue;
				const float d0 = std::hypot(ringCx(st.front()) - c.sx, ringCy(st.front()) - c.sy);
				const float d1 = std::hypot(ringCx(st.back()) - c.sx, ringCy(st.back()) - c.sy);
				if (d0 < bDd) { bDd = d0; bsi = static_cast<int>(si); flip = false; }
				if (d1 < bDd) { bDd = d1; bsi = static_cast<int>(si); flip = true; }
			}
			if (bsi < 0) continue;
			const auto& T0 = stock[bsi]; const int TN = static_cast<int>(T0.size());
			auto Tat = [&](int idx) -> const Ring& { return flip ? T0[TN - 1 - idx] : T0[idx]; };
			// seam ring k near the dock: body width, close to the connector start, small k
			int kcut = -1; float bestK = 1e30f;
			for (int k = 2; k < (std::min)(TN - 5, 90); ++k) {
				const Ring& tk = Tat(k);
				const float wT = ringW(tk);
				if (wT < 4.5f || wT > 12.5f) continue;
				const float d = std::hypot(ringCx(tk) - c.sx, ringCy(tk) - c.sy);
				const float sc = d + 0.03f * static_cast<float>(k);
				if (sc < bestK) { bestK = sc; kcut = k; }
			}
			if (kcut < 0) continue;
			const Ring& tk = Tat(kcut);
			const float wT = ringW(tk);
			const float tcx = ringCx(tk), tcy = ringCy(tk);
			const auto& M = mains[bm]; const int S = static_cast<int>(M.size());
			// main normal at attach ring
			float dMx, dMy; norm2(mcx[bm][(std::min)(bRing + 1, S - 1)] - mcx[bm][(std::max)(bRing - 1, 0)],
			                      mcy[bm][(std::min)(bRing + 1, S - 1)] - mcy[bm][(std::max)(bRing - 1, 0)], dMx, dMy);
			const float nx = -dMy, ny = dMx;
			const int side = ((tcx - mcx[bm][bRing]) * nx + (tcy - mcy[bm][bRing]) * ny) >= 0.0f ? 1 : -1;
			// window [m0..m1] on that bank: chord closest to stock ring width, near attach
			int bm0 = -1, bm1 = -1; float bestW = 1e30f;
			for (int len = 4; len <= 10; ++len) {
				for (int m0 = (std::max)(plans[bm].mcut, bRing - 8); m0 + len <= S - 1; ++m0) {
					if (m0 > bRing + 2) break;
					const int m1 = m0 + len;
					const Vtx& A = side > 0 ? M[m0].L : M[m0].R;
					const Vtx& Bp = side > 0 ? M[m1].L : M[m1].R;
					const float chord = dist2d(A, Bp);
					const float midx = 0.5f * (A.a[0] + Bp.a[0]), midy = 0.5f * (A.a[1] + Bp.a[1]);
					const float sc = std::fabs(chord - wT) + 0.25f * std::hypot(midx - tcx, midy - tcy) + 0.05f * static_cast<float>(std::abs(m0 - bRing));
					if (sc < bestW) { bestW = sc; bm0 = m0; bm1 = m1; }
				}
			}
			if (bm0 < 0) continue;
			// keep windows disjoint on the same bank
			bool overlap = false;
			for (const Window& w : plans[bm].windows) if (w.side == side && !(bm1 <= w.m0 || bm0 >= w.m1)) overlap = true;
			if (overlap) continue;
			used[bsi] = 1;
			plans[bm].windows.push_back(Window{side, bm0, bm1, bsi, kcut, flip});
			{
				char buf[192];
				std::snprintf(buf, sizeof buf, "trib main%d ring%d stock%d k=%d(w%.1f) window[%d..%d]%s chord=%.1f gap=%.1f",
				              bm, bRing, bsi, kcut, wT, bm0, bm1, side > 0 ? "L" : "R",
				              dist2d(side > 0 ? M[bm0].L : M[bm0].R, side > 0 ? M[bm1].L : M[bm1].R), bDd);
				weldInfo.push_back(buf);
			}
		}
	}

	// ---- emit ----
	Builder B;
	for (size_t mi = 0; mi < mains.size(); ++mi) {
		const auto& M = mains[mi]; const int S = static_cast<int>(M.size());
		const MainPlan& pl = plans[mi];
		const int mcut = pl.mcut;
		if (S < 24) {
			// too short for a source weld: keep it verbatim
			std::vector<uint32_t> li(S), ri(S);
			for (int i = 0; i < S; ++i) { li[i] = B.add(M[i].L); ri[i] = B.add(M[i].R); }
			for (int i = 0; i + 1 < S; ++i) { B.tri(li[i], ri[i], ri[i+1]); B.tri(li[i], ri[i+1], li[i+1]); }
			if (mainStarts) mainStarts->push_back(0);
			continue;
		}
		std::vector<uint32_t> mL(S, 0), mR(S, 0);
		for (int i = mcut; i < S; ++i) { mL[i] = B.add(M[i].L); mR[i] = B.add(M[i].R); }
		if (mainStarts) mainStarts->push_back(mcut);
		// main triangles, skipping the bank triangles inside tributary windows
		for (int i = mcut; i + 1 < S; ++i) {
			bool skipT1 = false, skipT2 = false;   // T1=(L_i,R_i,R_i+1) right bank; T2=(L_i,R_i+1,L_i+1) left bank
			for (const Window& w : pl.windows) {
				if (i < w.m0 || i >= w.m1) continue;
				if (w.side < 0) skipT1 = true; else skipT2 = true;
			}
			if (!skipT1) B.tri(mL[i], mR[i], mR[i+1]);
			if (!skipT2) B.tri(mL[i], mR[i+1], mL[i+1]);
		}
		// source weld: bridge / point-to-point + stock strip from kcut on
		if (pl.stockSi >= 0) {
			const auto& T0 = stock[pl.stockSi]; const int TN = static_cast<int>(T0.size());
			std::vector<Ring> T; T.reserve(TN);
			if (pl.stockFlipped) { for (int i = TN - 1; i >= 0; --i) T.push_back(T0[i]); } else T = T0;
			const int kcut = pl.kcut;
			const Vtx P0{{mcx[mi][mcut], mcy[mi][mcut], 0, 0, 0, 0, 0, 0}};
			const Vtx P1{{ringCx(T[kcut]), ringCy(T[kcut]), 0, 0, 0, 0, 0, 0}};
			const float D = dist2d(P0, P1);
			const bool direct = dist2d(M[mcut].L, T[kcut].L) + dist2d(M[mcut].R, T[kcut].R) <= dist2d(M[mcut].L, T[kcut].R) + dist2d(M[mcut].R, T[kcut].L);
			{
				char buf[160];
				std::snprintf(buf, sizeof buf, "main%d start=%d(w%.1f) stock%d k=%d(w%.1f) gap=%.1f %s", static_cast<int>(mi), mcut,
				              ringW(M[mcut]), pl.stockSi, kcut, ringW(T[kcut]), D, D <= 5.0f ? "p2p" : "bridge");
				weldInfo.push_back(buf);
			}
			uint32_t sLk = 0, sRk = 0;
			if (D <= 5.0f) {
				if (direct) { sLk = mL[mcut]; sRk = mR[mcut]; } else { sLk = mR[mcut]; sRk = mL[mcut]; }
			} else {
				const int Nseg = (std::max)(1, static_cast<int>(std::ceil(D / 1.65f)));
				float dMx, dMy; norm2(mcx[mi][mcut] - mcx[mi][(std::min)(mcut + 1, S - 1)], mcy[mi][mcut] - mcy[mi][(std::min)(mcut + 1, S - 1)], dMx, dMy);
				float dUx, dUy; norm2(ringCx(T[(std::min)(kcut + 1, TN - 1)]) - P1.a[0], ringCy(T[(std::min)(kcut + 1, TN - 1)]) - P1.a[1], dUx, dUy);
				float n0x = -dMy, n0y = dMx;
				if (n0x * (M[mcut].L.a[0] - P0.a[0]) + n0y * (M[mcut].L.a[1] - P0.a[1]) < 0) { n0x = -n0x; n0y = -n0y; }
				float n1x = -dUy, n1y = dUx;
				if (n1x * n0x + n1y * n0y < 0) { n1x = -n1x; n1y = -n1y; }
				const bool targetL_is_L = (n1x * (T[kcut].L.a[0] - P1.a[0]) + n1y * (T[kcut].L.a[1] - P1.a[1])) >= 0;
				const Vtx& tgtL = targetL_is_L ? T[kcut].L : T[kcut].R;
				const Vtx& tgtR = targetL_is_L ? T[kcut].R : T[kcut].L;
				const float hL0 = dist2d(M[mcut].L, P0), hR0 = dist2d(M[mcut].R, P0);
				const float hL1 = dist2d(tgtL, P1), hR1 = dist2d(tgtR, P1);
				const float Q0x = P0.a[0] + dMx * D / 3.0f, Q0y = P0.a[1] + dMy * D / 3.0f;
				const float Q1x = P1.a[0] - dUx * D / 3.0f, Q1y = P1.a[1] - dUy * D / 3.0f;
				const float ang0 = std::atan2(n0y, n0x), ang1 = std::atan2(n1y, n1x);
				float da = ang1 - ang0; while (da > 3.14159265f) da -= 6.2831853f; while (da < -3.14159265f) da += 6.2831853f;
				uint32_t prevL = mL[mcut], prevR = mR[mcut];
				for (int j = 1; j <= Nseg; ++j) {
					uint32_t curL, curR;
					if (j == Nseg) {
						const uint32_t tL = B.add(tgtL), tR = B.add(tgtR);
						if (targetL_is_L) { sLk = tL; sRk = tR; } else { sLk = tR; sRk = tL; }
						curL = tL; curR = tR;
					} else {
						const float t = static_cast<float>(j) / static_cast<float>(Nseg); const float u = 1.0f - t;
						const float ts = t*t*(3.0f-2.0f*t);
						Vtx vl = lerpV(M[mcut].L, tgtL, ts), vr = lerpV(M[mcut].R, tgtR, ts);
						const float bx = u*u*u*P0.a[0] + 3*u*u*t*Q0x + 3*u*t*t*Q1x + t*t*t*P1.a[0];
						const float by = u*u*u*P0.a[1] + 3*u*u*t*Q0y + 3*u*t*t*Q1y + t*t*t*P1.a[1];
						float dbx = 3*u*u*(Q0x-P0.a[0]) + 6*u*t*(Q1x-Q0x) + 3*t*t*(P1.a[0]-Q1x);
						float dby = 3*u*u*(Q0y-P0.a[1]) + 6*u*t*(Q1y-Q0y) + 3*t*t*(P1.a[1]-Q1y);
						float ll = std::sqrt(dbx*dbx + dby*dby); if (ll > 1e-9f) { dbx /= ll; dby /= ll; }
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
			// discarded dock-side stations as a narrowed cover strip (shares ring kcut)
			{
				const float capHalf = (std::max)(ringW(T[kcut]), 8.0f) * 0.5f;
				std::vector<uint32_t> pL(kcut), pR(kcut);
				for (int i = 0; i < kcut; ++i) {
					const float ccx = ringCx(T[i]), ccy = ringCy(T[i]);
					const float h = 0.5f * ringW(T[i]);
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
		// tributary windows: fan patch filling the removed bank triangles, then the
		// stock strip welded to the window chord A-B
		for (const Window& w : pl.windows) {
			const auto& T0 = stock[w.stockSi]; const int TN = static_cast<int>(T0.size());
			std::vector<Ring> T; T.reserve(TN);
			if (w.flip) { for (int i = TN - 1; i >= 0; --i) T.push_back(T0[i]); } else T = T0;
			const int k = w.kcut;
			const int m0 = w.m0, m1 = w.m1;
			const uint32_t idxA = w.side > 0 ? mL[m0] : mR[m0];
			const uint32_t idxB = w.side > 0 ? mL[m1] : mR[m1];
			// fan patch: A -> inner boundary vertices of the hole -> B
			std::vector<uint32_t> inner;
			inner.push_back(idxA);
			for (int j = m0; j < m1; ++j) {
				if (w.side > 0) { inner.push_back(mR[j + 1]); inner.push_back(mL[j + 1]); }
				else { inner.push_back(mL[j]); inner.push_back(mR[j + 1]); }
			}
			inner.back() = idxB;
			for (size_t i = 1; i + 1 < inner.size(); ++i) B.tri(inner[0], inner[i], inner[i + 1]);
			// weld stock ring k to chord A-B
			const Vtx& vA = w.side > 0 ? M[m0].L : M[m0].R;
			const Vtx& vB = w.side > 0 ? M[m1].L : M[m1].R;
			const Vtx P0{{0.5f*(vA.a[0]+vB.a[0]), 0.5f*(vA.a[1]+vB.a[1]), 0, 0, 0, 0, 0, 0}};
			const Vtx P1{{ringCx(T[k]), ringCy(T[k]), 0, 0, 0, 0, 0, 0}};
			const float D = dist2d(P0, P1);
			const bool swap = dist2d(vA, T[k].L) + dist2d(vB, T[k].R) > dist2d(vA, T[k].R) + dist2d(vB, T[k].L);
			uint32_t sLk = 0, sRk = 0;
			if (D <= 5.0f) {
				if (!swap) { sLk = idxA; sRk = idxB; } else { sLk = idxB; sRk = idxA; }
			} else {
				const int Nseg = (std::max)(1, static_cast<int>(std::ceil(D / 1.65f)));
				const uint32_t startL = swap ? idxB : idxA, startR = swap ? idxA : idxB;
				const Vtx& startVL = swap ? vB : vA; const Vtx& startVR = swap ? vA : vB;
				uint32_t prevL = startL, prevR = startR;
				const Vtx& tgtL = T[k].L; const Vtx& tgtR = T[k].R;
				for (int j = 1; j <= Nseg; ++j) {
					uint32_t curL, curR;
					if (j == Nseg) { curL = B.add(tgtL); curR = B.add(tgtR); }
					else {
						const float t = static_cast<float>(j) / static_cast<float>(Nseg);
						const float ts = t * t * (3.0f - 2.0f * t);
						curL = B.add(lerpV(startVL, tgtL, ts));
						curR = B.add(lerpV(startVR, tgtR, ts));
					}
					B.tri(prevL, prevR, curR); B.tri(prevL, curR, curL);
					prevL = curL; prevR = curR;
				}
				sLk = prevL; sRk = prevR;
			}
			// stock strip from ring k on (ring k uses the shared sLk/sRk)
			uint32_t prevL = sLk, prevR = sRk;
			for (int i = k + 1; i < TN; ++i) {
				const uint32_t curL = B.add(T[i].L), curR = B.add(T[i].R);
				B.tri(prevL, curL, curR); B.tri(prevL, curR, prevR);
				prevL = curL; prevR = curR;
			}
		}
	}
	// every unused stock strip verbatim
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
	if (why) {
		*why = "welded mesh: " + std::to_string(B.idx.size() / 3) + " triangles, " + std::to_string(B.v.size()) + " vertices";
		for (size_t k = 0; k < weldInfo.size(); ++k) *why += (k ? "; " : " | ") + weldInfo[k];
	}
	return true;
}

}} // namespace srvrender::greatriver
