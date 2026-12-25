# Full-map offline river mesh from the REAL snapshot + REAL stock thin-river dump.
# Local weld at each Great River source: the main ribbon starts at its station mcut
# (past the leafExtension hairpin, normal spacing); the stock thin strip's dock-side
# stations 0..k-1 (including the wide dead-end flare) are dropped; stock ring k is
# snapped onto main ring mcut (shared edge). Every other stock strip station/triangle
# is kept as is; main stations mcut..end are kept as is.
# usage: fullmap_rivers.py <snapshot.json> <snapshot.bin> <stock-river.txt> <outdir> [tag]
import json, os, sys, math
import numpy as np
from PIL import Image, ImageDraw
snap_json, snap_bin, stock_txt, outdir = sys.argv[1:5]
tag = sys.argv[5] if len(sys.argv) > 5 else "real"
os.makedirs(outdir, exist_ok=True)
snap = json.load(open(snap_json))
st = int(snap["stride"]); SX, SY = int(snap["samplesX"]), int(snap["samplesY"])
cw = (SX + st - 1) // st; ch = (SY + st - 1) // st
th = np.fromfile(snap_bin, dtype="<u2")[:cw * ch].astype(np.float32).reshape(ch, cw)
sx, sy, sz, ox, oy = snap["sx"], snap["sy"], snap["sz"], snap["ox"], snap["oy"]
waterZ = snap["waterZ"]; HW = 11.0

# ---- stock mesh ----
verts = []; idxs = []
for line in open(stock_txt):
    t = line.split()
    if not t: continue
    if t[0] == "v": verts.append(tuple(float(x) for x in t[1:]))
    elif t[0] == "i": idxs.append(int(t[1]))
pairs = [(verts[2 * k], verts[2 * k + 1]) for k in range(len(verts) // 2)]
strips = []; cur = []; prev = -1.0
for a, b in pairs:
    u1 = a[5]
    if cur and u1 <= prev - 1e-6: strips.append(cur); cur = []
    cur.append((a, b)); prev = u1
if cur: strips.append(cur)
stock = []
for s in strips:
    L = np.array([[a[0], a[1]] for a, b in s], np.float64); R = np.array([[b[0], b[1]] for a, b in s], np.float64)
    stock.append({"L": L, "R": R, "C": 0.5 * (L + R), "W": np.linalg.norm(L - R, axis=1), "z": np.array([a[2] for a, b in s])})
print("stock strips", len(stock), "stations", sum(len(s["C"]) for s in stock), "verts", len(verts), "indices", len(idxs))

def banks(pts):
    C = np.array([[p[0], p[1]] for p in pts], np.float64)
    sc = np.array([p[2] for p in pts]); lf = np.array([p[4] for p in pts]); rf = np.array([p[5] for p in pts])
    n = len(C); N = np.zeros((n, 2))
    for i in range(n):
        a = C[max(0, i - 1)]; b = C[min(n - 1, i + 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]; Ln = math.hypot(dx, dy) or 1.0
        N[i] = (-dy / Ln, dx / Ln)
    return C, N, C + N * (HW * sc * lf)[:, None], C - N * (HW * sc * rf)[:, None]

snap_paths = snap["paths"]
mains = [p for p in snap_paths if p["prio"] == 0]

# ---- offline equivalent of the runtime valley restore (CarveChannel) ----
# The snapshot is taken BEFORE the runtime carve/restore, so its terrain still has
# the EXE's old thin-river valley (shallow trench, lower than the tile's normal
# ground). Apply the same restore the runtime does: per Great River tile, the mode
# of all land sample heights is the normal ground; land samples 10.5..72 units from
# the main path are raised to it. Sea/lake samples are never touched.
mains_xy = [np.array([[q[0], q[1]] for q in p["pts"]], np.float64) for p in mains]
def _dist_to_main(px, py, M):
    best = 1e18
    for k in range(len(M) - 1):
        a = M[k]; b = M[k + 1]; dx = b[0] - a[0]; dy = b[1] - a[1]; dd = dx * dx + dy * dy
        t = 0.0 if dd < 1e-12 else max(0.0, min(1.0, ((px - a[0]) * dx + (py - a[1]) * dy) / dd))
        ex = a[0] + t * dx - px; ey = a[1] + t * dy - py
        d2 = ex * ex + ey * ey
        if d2 < best: best = d2
    return math.sqrt(best)
import collections as _collections
_tiles = set()
for ty in range(0, SY // 64):
    for tx in range(0, SX // 64):
        hx = tx - (ty >> 1); wx = hx * 64 + ty * 32 + 32 - ox; wy = ((ty * 64 + 128) * sy) - oy
        for M in mains_xy:
            if np.min(np.hypot(M[:, 0] - wx, M[:, 1] - wy)) < 38.0: _tiles.add((tx, ty)); break
_restored = 0
for tx, ty in sorted(_tiles):
    hx = tx - (ty >> 1); tcx = hx * 64 + ty * 32 + 32 - ox; tcy = ((ty * 64 + 128) * sy) - oy
    M = min(mains_xy, key=lambda m: np.min(np.hypot(m[:, 0] - tcx, m[:, 1] - tcy)))
    R = 38.0
    tc0 = max(0, int(math.floor((tcx - R + ox) / (sx * st)))); tc1 = min(cw - 1, int(math.ceil((tcx + R + ox) / (sx * st))))
    tr0 = max(0, int(math.floor((tcy - R + oy) / (sy * st)))); tr1 = min(ch - 1, int(math.ceil((tcy + R + oy) / (sy * st))))
    hist = _collections.Counter(); land = 0; cells = []
    for r in range(tr0, tr1 + 1):
        py = (r * st) * sy - oy
        for c in range(tc0, tc1 + 1):
            px = (c * st) * sx - ox
            ddx = (px - tcx) / 34.0; ddy = (py - tcy) / 34.0; ax = abs(ddx); ay = abs(ddy)
            if ax > 0.75 or ay > 0.75 or ax + ay * 0.577 > 0.85: continue
            di = _dist_to_main(px, py, M); hb = int(th[r, c]) >> 8
            if hb * 0.2 < waterZ + 0.3: continue
            hist[hb] += 1; land += 1; cells.append((r, c, di, hb))
    if land < 80: continue
    normalByte = hist.most_common(1)[0][0]
    for r, c, di, hb in cells:
        if 10.5 < di <= 72.0 and hb < normalByte:
            th[r, c] = float(normalByte << 8); _restored += 1
print("offline valley restore: tiles", len(_tiles), "land samples raised", _restored)
used_stock = {}

def stock_triangles(L, R, i0, i1):
    out = []
    for i in range(i0, i1):
        # stock diagonal: (L_i, L_{i+1}, R_{i+1}) and (L_i, R_{i+1}, R_i)
        out.append((L[i], L[i + 1], R[i + 1])); out.append((L[i], R[i + 1], R[i]))
    return out

main_draw = []   # list of (tris, name, mcut)
bridge_tris = []   # generated interpolated rings between main start and stock ring k
thin_draw = []   # stock strips kept
source_info = []
for mi, mp in enumerate(mains):
    MC, MN, ML, MR = banks(mp["pts"]); nM = len(MC); mMouth = MC[-1]; mStart = MC[0]
    # candidate main start past the hairpin: distance to mouth decreasing for 12 stations, spacing >= 1.15 for 10
    cand = []
    for i in range(4, min(nM - 20, 260)):
        ok = True; dpl = np.linalg.norm(mMouth - MC[i])
        for j in range(1, 13):
            d2 = np.linalg.norm(mMouth - MC[i + j])
            if d2 >= dpl: ok = False; break
            dpl = d2
        if ok:
            for j in range(0, 10):
                if np.linalg.norm(MC[i + j + 1] - MC[i + j]) < 1.15: ok = False; break
        if ok: cand.append(i)
    # nearest unused stock strip end (dock) to main start
    bestS = None
    for si, S in enumerate(stock):
        if si in used_stock: continue
        d0 = np.linalg.norm(S["C"][0] - mStart); d1 = np.linalg.norm(S["C"][-1] - mStart)
        dd = min(d0, d1)
        if bestS is None or dd < bestS[0]: bestS = (dd, si, d0 <= d1)
    if cand and bestS and bestS[0] <= 120.0:
        dd, si, firstIsDock = bestS; used_stock[si] = mi
        S = stock[si]
        L, R, C, W = S["L"].copy(), S["R"].copy(), S["C"].copy(), S["W"].copy()
        if not firstIsDock:
            L, R, C, W = L[::-1].copy(), R[::-1].copy(), C[::-1].copy(), W[::-1].copy()
        # choose main start station i and first kept stock station k jointly by
        # width match, tangent alignment and proximity; a smooth transition bridge
        # (interpolated rings) connects main ring i to stock ring k.
        def nrm(v):
            L2 = np.linalg.norm(v); return v / (L2 if L2 > 1e-9 else 1.0)
        best = None
        for i in cand:
            wM = np.linalg.norm(ML[i] - MR[i]); dM = nrm(MC[min(i + 1, nM - 1)] - MC[i])
            for k in range(2, len(C) - 4):
                wT = W[k]
                if wT < 4.5 or wT > 12.5: continue       # stock river body only (not the wide flare)
                # stock flow downstream at k = from station k+1 toward k
                dS = nrm(C[k] - C[k + 1])
                cosang = float(np.dot(dS, dM))
                chord = C[k] - MC[i]; dist = float(np.linalg.norm(chord))
                if dist < 1e-6: dist = 1e-6
                if dist > 55.0: continue          # stay near the dock: do not cut off a long stretch of the original river
                if k > 60: continue
                cd = chord / dist
                # chord alignment: leaving main upstream along -dM and arriving at the
                # stock ring along its upstream tangent. Both near +1 means the bridge
                # is a gentle short taper instead of an S/omega loop.
                a1 = float(np.dot(cd, -dM)); dUpk = nrm(C[min(k + 1, len(C) - 1)] - C[k]); a2 = float(np.dot(cd, dUpk))
                score = 3.0 * (1.0 - a1) + 3.0 * (1.0 - a2) + 2.0 * (1.0 - cosang) + 0.15 * abs(wM - wT) + 0.012 * dist + 0.004 * (i - min(cand)) + 0.004 * k
                if best is None or score < best[0]: best = (score, i, k)
        if best is None:
            used_stock.pop(si, None); mcut, k = 0, None
        else:
            _, mcut, k = best
            D = float(np.linalg.norm(C[k] - MC[mcut]))
            direct = np.linalg.norm(ML[mcut] - L[k]) + np.linalg.norm(MR[mcut] - R[k])
            cross = np.linalg.norm(ML[mcut] - R[k]) + np.linalg.norm(MR[mcut] - L[k])
            if D <= 5.0:
                # POINT-TO-POINT: the distance is within one station; snap the stock
                # ring k's two vertices onto the main ring mcut's two vertices. No
                # bridge: main's next triangle and stock's next triangle share the
                # exact same two vertex coordinates (single shared edge).
                Lk = L.copy(); Rk = R.copy()
                if direct <= cross: Lk[k] = ML[mcut]; Rk[k] = MR[mcut]
                else: Lk[k] = MR[mcut]; Rk[k] = ML[mcut]
                thin_draw.append((stock_triangles(Lk, Rk, k, len(Lk) - 1), "stock strip %d (point-to-point welded from station %d)" % (si, k)))
                source_info.append({"main": mi, "strip": si, "main_start_station": mcut, "stock_seam_station": k, "main_ring_w": float(np.linalg.norm(ML[mcut] - MR[mcut])), "stock_ring_w": float(W[k]), "stock_dock_dist": float(dd), "stock_stations_kept": len(Lk) - k, "seam": (ML[mcut], MR[mcut]), "seam2": (ML[mcut], MR[mcut]), "bridge_segments": 0, "gap": D})
                print("SOURCE main %d <- stock strip %d: POINT-TO-POINT main start=%d (w %.2f) = stock ring k=%d (was w %.2f), gap %.1f; stock stations kept %d" % (mi, si, mcut, np.linalg.norm(ML[mcut] - MR[mcut]), k, W[k], D, len(Lk) - k))
            else:
                Nseg = max(1, int(math.ceil(D / 1.65)))
                dMain = nrm(MC[min(mcut + 1, nM - 1)] - MC[mcut])
                # centreline cubic Bezier from main ring mcut to stock ring k, turning
                # smoothly: start tangent = upstream at the main start, end tangent =
                # upstream along the stock thin river at k.
                P0 = MC[mcut]; P1 = C[k]
                t0 = nrm(MC[mcut] - MC[min(mcut + 1, nM - 1)])   # upstream at main start
                t1 = nrm(C[min(k + 1, len(C) - 1)] - C[k])       # upstream along stock at k
                Q0 = P0 + t0 * (D / 3.0); Q1 = P1 - t1 * (D / 3.0)
                n0 = np.array([-t0[1], t0[0]])
                if np.dot(n0, ML[mcut] - P0) < 0: n0 = -n0
                # which stock bank lies on the same side as main's left bank at the far
                # end? (after the bridge turns, the stock normal can be opposite)
                n1 = np.array([-t1[1], t1[0]])
                if np.dot(n1, n0) < 0: n1 = -n1
                if np.dot(n1, L[k] - P1) >= 0: tgtL, tgtR = L[k], R[k]
                else: tgtL, tgtR = R[k], L[k]
                hL0 = np.linalg.norm(ML[mcut] - P0); hR0 = np.linalg.norm(MR[mcut] - P0)
                hL1 = np.linalg.norm(tgtL - P1); hR1 = np.linalg.norm(tgtR - P1)
                rings = [(ML[mcut], MR[mcut])]
                for j in range(1, Nseg):
                    t = j / float(Nseg); u = 1.0 - t
                    B = u*u*u*P0 + 3*u*u*t*Q0 + 3*u*t*t*Q1 + t*t*t*P1
                    dB = 3*u*u*(Q0-P0) + 6*u*t*(Q1-Q0) + 3*t*t*(P1-Q1)
                    Lt = np.linalg.norm(dB); dB = dB / (Lt if Lt > 1e-9 else 1.0)
                    nn = np.array([-dB[1], dB[0]])
                    # keep the normal continuous with the start normal; for a >90 deg
                    # turn compare with the locally expected rotated normal instead
                    ang0 = math.atan2(n0[1], n0[0]); ang1 = math.atan2(n1[1], n1[0])
                    da = (ang1 - ang0 + math.pi) % (2 * math.pi) - math.pi
                    want = ang0 + da * t
                    wa = math.atan2(nn[1], nn[0])
                    if math.cos(wa - want) < 0: nn = -nn
                    hL = hL0 + (hL1 - hL0) * t; hR = hR0 + (hR1 - hR0) * t
                    rings.append((B + nn * hL, B - nn * hR))
                rings.append((tgtL, tgtR))
                for j in range(len(rings) - 1):
                    a0, b0 = rings[j]; a1, b1 = rings[j + 1]
                    bridge_tris.append((a0, b0, b1)); bridge_tris.append((a0, b1, a1))
                thin_draw.append((stock_triangles(L, R, k, len(L) - 1), "stock strip %d (welded, from station %d)" % (si, k)))
                source_info.append({"main": mi, "strip": si, "main_start_station": mcut, "stock_seam_station": k, "main_ring_w": float(np.linalg.norm(ML[mcut] - MR[mcut])), "stock_ring_w": float(W[k]), "stock_dock_dist": float(dd), "stock_stations_kept": len(L) - k, "seam": (ML[mcut], MR[mcut]), "seam2": (L[k], R[k]), "bridge_segments": Nseg, "gap": D})
                print("SOURCE main %d <- stock strip %d: main start=%d (w %.2f) -> stock k=%d (w %.2f), gap %.1f, bridge segs %d, tangent cos %.3f; stock stations kept %d" % (mi, si, mcut, np.linalg.norm(ML[mcut] - MR[mcut]), k, W[k], D, Nseg, float(np.dot(nrm(C[k] - C[k + 1]), dMain)), len(L) - k))
    else:
        mcut = 0
    tris = []
    for i in range(mcut, nM - 1):
        tris.append((ML[i], MR[i], MR[i + 1])); tris.append((ML[i], MR[i + 1], ML[i + 1]))
    main_draw.append((tris, "main %d" % mi, mcut))
# remaining stock strips: original triangles
for si, S in enumerate(stock):
    if si in used_stock: continue
    thin_draw.append((stock_triangles(S["L"], S["R"], 0, len(S["L"]) - 1), "stock strip %d" % si))

main_tris = [t for tr, _, _ in main_draw for t in tr]
thin_tris = [t for tr, _ in thin_draw for t in tr]
print("main triangles", len(main_tris), "thin triangles", len(thin_tris), "bridge triangles", len(bridge_tris), "total", len(main_tris) + len(thin_tris) + len(bridge_tris), "welded sources", len(source_info))
# bounds from terrain sample grid
xmin, xmax = -ox, -ox + (SX - 1) * sx
ymin, ymax = -oy, -oy + (SY - 1) * sy

def render(filename, crop=None, outw=2600, wire=False, title=""):
    if crop is None:
        cx0, cx1, cy0, cy1 = xmin, xmax, ymin, ymax
    else:
        cx0, cx1, cy0, cy1 = crop
    scale = outw / (cx1 - cx0); outh = int(round((cy1 - cy0) * scale))
    xs = cx0 + (np.arange(outw, dtype=np.float32) + 0.5) / scale
    ys = cy0 + (np.arange(outh, dtype=np.float32) + 0.5) / scale
    fx = (xs + ox) / (sx * st); fy = (ys + oy) / (sy * st)
    c0i = np.clip(np.floor(fx).astype(np.int32), 0, cw - 2); r0i = np.clip(np.floor(fy).astype(np.int32), 0, ch - 2)
    fc = (fx - np.floor(fx))[None, :]; fr = (fy - np.floor(fy))[:, None]
    h00 = th[r0i][:, c0i]; h10 = th[r0i][:, c0i + 1]; h01 = th[r0i + 1][:, c0i]; h11 = th[r0i + 1][:, c0i + 1]
    z = ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) / 255.0 * sz
    dzdx = np.gradient(z, axis=1) * scale; dzdy = np.gradient(z, axis=0) * scale
    shade = np.clip(0.95 - 2.6 * (dzdx * 0.55 + dzdy * 0.45), 0.55, 1.35)
    zs = np.array([waterZ - 0.9, waterZ + 0.35, waterZ + 0.75, waterZ + 1.2, waterZ + 2.2, waterZ + 4.5, waterZ + 12.0], np.float32)
    cols = np.array([[30, 62, 74], [46, 80, 84], [92, 94, 78], [150, 130, 96], [200, 180, 134], [136, 150, 96], [140, 156, 100]], np.float32)
    rgb = np.stack([np.interp(z, zs, cols[:, kk]) for kk in range(3)], axis=-1)
    bg = Image.fromarray(np.clip(rgb * shade[..., None], 0, 255).astype(np.uint8), "RGB").convert("RGBA")
    def p2px(pt): return ((pt[0] - cx0) * scale, (pt[1] - cy0) * scale)
    over = Image.new("RGBA", (outw, outh), (0, 0, 0, 0)); od = ImageDraw.Draw(over)
    for a, b, c in thin_tris: od.polygon([p2px(a), p2px(b), p2px(c)], fill=(110, 166, 204, 225))
    for a, b, c in bridge_tris: od.polygon([p2px(a), p2px(b), p2px(c)], fill=(108, 186, 170, 225))
    for a, b, c in main_tris: od.polygon([p2px(a), p2px(b), p2px(c)], fill=(84, 150, 210, 225))
    img = Image.alpha_composite(bg, over)
    # hex grid (128 x 84 storage rows, pointy-top hexes, 64 world units flat-to-flat)
    gxlay = Image.new("RGBA", (outw, outh), (0, 0, 0, 0)); gd = ImageDraw.Draw(gxlay)
    Rhex = 64.0 / math.sqrt(3.0)
    for gy in range(0, SY // 64):
        for gx in range(0, SX // 64):
            hxg = gx - (gy >> 1)
            wx = hxg * 64 + gy * 32 + 32 - ox
            wy = (gy * 64 + 128) * sy - oy
            if wx < cx0 - 45 or wx > cx1 + 45 or wy < cy0 - 45 or wy > cy1 + 45: continue
            pts = []
            for k in range(6):
                ang = math.radians(90 + 60 * k)
                pts.append(p2px((wx + Rhex * math.cos(ang), wy + Rhex * math.sin(ang))))
            gd.line(pts + [pts[0]], fill=(250, 244, 220, 78 if outw > 2000 else 120), width=1 if outw > 2000 else 2)
    img = Image.alpha_composite(img, gxlay)
    if wire:
        dr = ImageDraw.Draw(img)
        for a, b, c in thin_tris:
            pa, pb, pc = p2px(a), p2px(b), p2px(c); dr.line([pa, pb, pb, pc, pc, pa], fill=(25, 55, 80, 255), width=1)
        for a, b, c in main_tris:
            pa, pb, pc = p2px(a), p2px(b), p2px(c); dr.line([pa, pb, pb, pc, pc, pa], fill=(18, 50, 86, 255), width=1)
        for a, b, c in bridge_tris:
            pa, pb, pc = p2px(a), p2px(b), p2px(c); dr.line([pa, pb, pb, pc, pc, pa], fill=(10, 95, 80, 255), width=1)
    dr = ImageDraw.Draw(img)
    for inf in source_info:
        A, B = inf["seam"]; A2, B2 = inf["seam2"]
        if crop is not None:
            dr.line([p2px(A), p2px(B)], fill=(255, 225, 70, 255), width=3)
            dr.line([p2px(A2), p2px(B2)], fill=(255, 170, 60, 255), width=3)
    if title:
        dr.rectangle([0, 0, outw, 24], fill=(18, 22, 26, 235)); dr.text((8, 5), title, fill=(235, 235, 220))
    path = os.path.join(outdir, filename); img.convert("RGB").save(path); print("saved", path, outw, outh)

render("%s_fullmap_rivers.png" % tag, None, 3000, False, "ALL RIVERS OF THE MAP (real snapshot + real stock mesh): %d main + %d thin + %d bridge = %d tris; 3 welded sources; stock strips %d" % (len(main_tris), len(thin_tris), len(bridge_tris), len(main_tris) + len(thin_tris) + len(bridge_tris), len(stock)))
render("%s_fullmap_rivers_wire.png" % tag, None, 4096, True, "ALL RIVERS wireframe 4096px: %d tris; yellow/orange = shared source ring edges" % (len(main_tris) + len(thin_tris) + len(bridge_tris)))
# closeups around each welded source
for inf in source_info:
    A, B = inf["seam"]; cx, cy = 0.5 * (A + B); half = 130.0
    render("%s_source_m%d.png" % (tag, inf["main"]), (cx - half, cx + half, cy - half, cy + half), 1100, True, "SOURCE weld: main %d ring %d (w %.2f) <-> stock strip %d ring %d (w %.2f); bridge %d segs, gap %.1f; yellow/orange = shared ring edges" % (inf["main"], inf["main_start_station"], inf["main_ring_w"], inf["strip"], inf["stock_seam_station"], inf["stock_ring_w"], inf["bridge_segments"], inf["gap"]))
