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
used_stock = {}

def stock_triangles(L, R, i0, i1):
    out = []
    for i in range(i0, i1):
        # stock diagonal: (L_i, L_{i+1}, R_{i+1}) and (L_i, R_{i+1}, R_i)
        out.append((L[i], L[i + 1], R[i + 1])); out.append((L[i], R[i + 1], R[i]))
    return out

main_draw = []   # list of (tris, name, mcut)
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
        # choose main start mcut and stock seam ring k with matching width
        best = None
        for i in cand:
            wM = np.linalg.norm(ML[i] - MR[i])
            for k in range(2, len(C) - 4):
                wT = W[k]
                if wT < 4.5 or wT > 22.0: continue       # any stock ring that can meet the main's first normal width
                score = abs(wM - wT) + 0.015 * (i - min(cand)) + 0.015 * k
                if best is None or score < best[0]: best = (score, i, k)
        if best is None:
            used_stock.pop(si, None); mcut, k = 0, None
        else:
            _, mcut, k = best
            # bank mapping: stock ring k -> main ring mcut without crossing
            if np.linalg.norm(L[k] - ML[mcut]) + np.linalg.norm(R[k] - MR[mcut]) <= np.linalg.norm(L[k] - MR[mcut]) + np.linalg.norm(R[k] - ML[mcut]):
                tl0, tr0 = ML[mcut].copy(), MR[mcut].copy(); smL, smR = L[k], R[k]
            else:
                tl0, tr0 = MR[mcut].copy(), ML[mcut].copy(); smL, smR = R[k], L[k]
            # shared seam = main ring mcut (unchanged); stock ring k is snapped onto it.
            # k is chosen so the stock ring width already equals the main ring width.
            tL = np.vstack([tl0[None, :], L[k + 1:]]); tR = np.vstack([tr0[None, :], R[k + 1:]])
            thin_draw.append((stock_triangles(tL, tR, 0, len(tL) - 1), "stock strip %d (welded)" % si))
            source_info.append({"main": mi, "strip": si, "main_start_station": mcut, "stock_seam_station": k, "main_ring_w": float(np.linalg.norm(ML[mcut] - MR[mcut])), "stock_ring_w": float(W[k]), "stock_dock_dist": float(dd), "stock_stations_kept": len(tL), "seam": (tl0, tr0)})
            print("SOURCE main %d <- stock strip %d main start=%d seam width %.2f (stock k=%d width %.2f); thin stations kept %d" % (mi, si, mcut, np.linalg.norm(ML[mcut] - MR[mcut]), k, W[k], len(tL)))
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
print("main triangles", len(main_tris), "thin triangles", len(thin_tris), "total", len(main_tris) + len(thin_tris), "welded sources", len(source_info))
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
    for a, b, c in main_tris: od.polygon([p2px(a), p2px(b), p2px(c)], fill=(84, 150, 210, 225))
    img = Image.alpha_composite(bg, over)
    if wire:
        dr = ImageDraw.Draw(img)
        for a, b, c in thin_tris:
            pa, pb, pc = p2px(a), p2px(b), p2px(c); dr.line([pa, pb, pb, pc, pc, pa], fill=(25, 55, 80, 255), width=1)
        for a, b, c in main_tris:
            pa, pb, pc = p2px(a), p2px(b), p2px(c); dr.line([pa, pb, pb, pc, pc, pa], fill=(18, 50, 86, 255), width=1)
    dr = ImageDraw.Draw(img)
    for inf in source_info:
        A, B = inf["seam"]
        if crop is not None:
            dr.line([p2px(A), p2px(B)], fill=(255, 225, 70, 255), width=3)
    if title:
        dr.rectangle([0, 0, outw, 24], fill=(18, 22, 26, 235)); dr.text((8, 5), title, fill=(235, 235, 220))
    path = os.path.join(outdir, filename); img.convert("RGB").save(path); print("saved", path, outw, outh)

render("%s_fullmap_rivers.png" % tag, None, 3000, False, "ALL RIVERS OF THE MAP (real snapshot + real stock mesh): %d main tris + %d thin tris = %d tris; 3 welded sources; stock strips %d" % (len(main_tris), len(thin_tris), len(main_tris) + len(thin_tris), len(stock)))
render("%s_fullmap_rivers_wire.png" % tag, None, 4096, True, "ALL RIVERS wireframe 4096px: %d tris; yellow = shared source seam edges" % (len(main_tris) + len(thin_tris)))
# closeups around each welded source
for inf in source_info:
    A, B = inf["seam"]; cx, cy = 0.5 * (A + B); half = 130.0
    render("%s_source_m%d.png" % (tag, inf["main"]), (cx - half, cx + half, cy - half, cy + half), 1100, True, "SOURCE local weld: main %d start station %d (ring %.2f) <- stock strip %d seam station %d (ring %.2f); yellow = shared edge" % (inf["main"], inf["main_start_station"], inf["main_ring_w"], inf["strip"], inf["stock_seam_station"], inf["stock_ring_w"]))
