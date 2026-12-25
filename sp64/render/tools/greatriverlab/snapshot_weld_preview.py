# Offline LOCAL WELD on the REAL map snapshot (river-snapshot-latest.json/.bin)
# plus the real tapped stock thin-river mesh (stock-river-<load>.txt).
# usage: snapshot_weld_preview.py <snapshot.json> <snapshot.bin> <stock-river.txt> <out.png> [max_junctions] [half_world]
import json, os, sys, math
import numpy as np
from PIL import Image, ImageDraw

snap_json, snap_bin, stock_txt, out_png = sys.argv[1:5]
maxJ = int(sys.argv[5]) if len(sys.argv) > 5 else 6
half_arg = float(sys.argv[6]) if len(sys.argv) > 6 else 0.0
snap = json.load(open(snap_json))
st = int(snap["stride"]); SX, SY = int(snap["samplesX"]), int(snap["samplesY"])
cw = (SX + st - 1) // st; ch = (SY + st - 1) // st
rawh = np.fromfile(snap_bin, dtype="<u2")
th = rawh[:cw * ch].astype(np.float32).reshape(ch, cw)
sx, sy, sz, ox, oy = snap["sx"], snap["sy"], snap["sz"], snap["ox"], snap["oy"]
waterZ = snap["waterZ"]; HW = 11.0

# ---- real stock thin-river strips: stations are vertex pairs (2k,2k+1) in order ----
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
    C = 0.5 * (L + R); stock.append({"L": L, "R": R, "C": C, "W": np.linalg.norm(L - R, axis=1), "z": np.array([a[2] for a, b in s]), "u1": np.array([a[5] for a, b in s])})
print("stock strips", len(stock), "stations", sum(len(s["C"]) for s in stock))

P = snap["paths"]
main = [p for p in P if p["prio"] == 0][0]
conns = [p for p in P if p["prio"] == 2]

def banks(pts):
    C = np.array([[p[0], p[1]] for p in pts], np.float64)
    sc = np.array([p[2] for p in pts]); lf = np.array([p[4] for p in pts]); rf = np.array([p[5] for p in pts])
    n = len(C); N = np.zeros((n, 2))
    for i in range(n):
        a = C[max(0, i - 1)]; b = C[min(n - 1, i + 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]; Ln = math.hypot(dx, dy) or 1.0
        N[i] = (-dy / Ln, dx / Ln)
    return C, N, C + N * (HW * sc * lf)[:, None], C - N * (HW * sc * rf)[:, None]

MC, MN, ML, MR = banks(main["pts"])
plans = []; used_stock = set(); removed_ids = set(); patch_tris = []; thin_tris = []; inner_pts = []

def choose_seam_and_window(T, probe, Bnd, MLb):
    """Pick stock ring k (body width, past the dead-end flare) and a main window
    whose chord length matches the ring width near the stock dock."""
    W = T["W"]; C = T["C"]
    # nearest main station to the stock dock (probe is connector start / main start)
    dm0 = np.linalg.norm(MC - probe, axis=1); mi0 = int(np.argmin(dm0))
    best = None
    for k in range(4, len(C) - 4):
        wT = W[k]
        if wT < 4.5 or wT > 11.5: continue          # river body, not the wide flare
        for kwin in range(4, 13):
            for m0 in range(max(0, mi0 - 40), min(len(MC) - kwin - 1, mi0 + 25)):
                m1 = m0 + kwin; A, Bp = Bnd[m0], Bnd[m1]
                chord = np.linalg.norm(Bp - A)
                gap = abs(chord - wT)
                if gap > 1.8: continue
                # prefer a seam close to the dock (small k) and near the projection
                score = gap + 0.01 * k + 0.01 * abs(m0 - mi0)
                if best is None or score < best[0]: best = (score, k, m0, m1)
    return best

for conn in conns:
    if len(plans) >= maxJ: break
    c0 = np.array(conn["pts"][0][:2])
    # match the unused stock strip whose end is nearest this connector's start
    cand = []
    for si, S in enumerate(stock):
        if si in used_stock: continue
        d0 = min(np.linalg.norm(S["C"][0] - c0), np.linalg.norm(S["C"][-1] - c0))
        cand.append((d0, si))
    if not cand: continue
    d0, si = min(cand)
    if d0 > 180.0: continue
    S = stock[si]
    if np.linalg.norm(S["C"][-1] - c0) < np.linalg.norm(S["C"][0] - c0):
        L = S["L"][::-1].copy(); R = S["R"][::-1].copy(); C = S["C"][::-1].copy(); W = S["W"][::-1].copy(); z = S["z"][::-1].copy()
    else:
        L, R, C, W, z = S["L"].copy(), S["R"].copy(), S["C"].copy(), S["W"].copy(), S["z"].copy()
    # side of the connector start relative to main
    mi = int(np.argmin(np.linalg.norm(MC - 0.5 * (L[0] + R[0]), axis=1)))
    side = 1 if np.dot(C[0] - MC[mi], MN[mi]) >= 0 else -1
    Bnd = ML if side > 0 else MR
    best = None
    for k in range(4, len(C) - 4):
        wT = W[k]
        if wT < 4.5 or wT > 11.5: continue
        for kwin in range(4, 13):
            for m0 in range(max(0, mi - 45), min(len(MC) - kwin - 1, mi + 25)):
                m1 = m0 + kwin; A, Bp = Bnd[m0], Bnd[m1]
                chord = np.linalg.norm(Bp - A)
                gap = abs(chord - wT)
                if gap > 2.0: continue
                score = gap + 0.01 * k + 0.01 * abs(m0 - mi)
                if best is None or score < best[0]: best = (score, k, m0, m1)
    if best is None: continue
    _, k, m0, m1 = best
    used_stock.add(si)
    A, Bp = Bnd[m0], Bnd[m1]; seamW = W[k]
    # thin bank mapping avoids crossing
    if np.linalg.norm(L[k] - A) + np.linalg.norm(R[k] - Bp) <= np.linalg.norm(L[k] - Bp) + np.linalg.norm(R[k] - A):
        tl0, tr0 = A, Bp
    else:
        tl0, tr0 = Bp, A
    tl = [tl0] + [tuple(v) for v in L[k + 1:]]; tr = [tr0] + [tuple(v) for v in R[k + 1:]]
    for i in range(len(tl) - 1): thin_tris.append((tl[i], tr[i], tr[i + 1])); thin_tris.append((tl[i], tr[i + 1], tl[i + 1]))
    for j in range(m0, m1): removed_ids.add(2 * j + (1 if side > 0 else 0))
    if side > 0:
        inner = [A]
        for j in range(m0, m1): inner.append(MR[j + 1]); inner.append(ML[j + 1])
    else:
        inner = [A]
        for j in range(m0, m1): inner.append(ML[j]); inner.append(MR[j + 1])
    inner[-1] = Bp
    for i in range(1, len(inner) - 1): patch_tris.append((inner[0], inner[i], inner[i + 1]))
    inner_pts += inner[1:-1]
    plans.append({"kind": "mid", "strip": si, "stock_dock_dist": d0, "k": k, "m0": m0, "m1": m1, "side": "L" if side > 0 else "R", "seamW": seamW, "chord": np.linalg.norm(Bp - A), "thin_stations": len(tl), "A": A, "B": Bp})
    print("MID: strip %d (dock dist %.1f) k=%d seamW=%.2f main[%d..%d] side=%s chord=%.2f thin stations kept=%d" % (si, d0, k, seamW, m0, m1, "L" if side > 0 else "R", np.linalg.norm(Bp - A), len(tl)))

main_start = 0
main_tris = []
for i in range(main_start, len(MC) - 1):
    if (2 * i) not in removed_ids: main_tris.append((ML[i], MR[i], MR[i + 1]))
    if (2 * i + 1) not in removed_ids: main_tris.append((ML[i], MR[i + 1], ML[i + 1]))
print("plans", len(plans), "main kept", len(main_tris), "removed", len(removed_ids), "patch", len(patch_tris), "thin", len(thin_tris))
if not plans: raise SystemExit("no junction welded from the snapshot")
if half_arg > 0: half = half_arg
else: half = 110.0
cx, cy = plans[0]["A"]; 
if len(plans) > 1: cx, cy = np.mean([p["A"] for p in plans], axis=0)
imgN = 1000; scale = imgN / (2 * half)
xs = (cx - half) + (np.arange(imgN, dtype=np.float32) + 0.5) / scale
ys = (cy - half) + (np.arange(imgN, dtype=np.float32) + 0.5) / scale
fx = (xs + ox) / (sx * st); fy = (ys + oy) / (sy * st)
c0i = np.clip(np.floor(fx).astype(np.int32), 0, cw - 2); r0i = np.clip(np.floor(fy).astype(np.int32), 0, ch - 2)
fc = (fx - np.floor(fx))[None, :]; fr = (fy - np.floor(fy))[:, None]
h00 = th[r0i][:, c0i]; h10 = th[r0i][:, c0i + 1]; h01 = th[r0i + 1][:, c0i]; h11 = th[r0i + 1][:, c0i + 1]
z = ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) / 255.0 * sz
dzdx = np.gradient(z, axis=1) * scale; dzdy = np.gradient(z, axis=0) * scale
shade = np.clip(0.95 - 2.6 * (dzdx * 0.55 + dzdy * 0.45), 0.55, 1.35)
zs = np.array([waterZ - 0.8, waterZ + 0.4, waterZ + 0.75, waterZ + 1.1, waterZ + 2.0, waterZ + 4.0, waterZ + 10.0], np.float32)
cols = np.array([[30, 62, 74], [46, 80, 84], [92, 94, 78], [150, 130, 96], [200, 180, 134], [136, 150, 96], [140, 156, 100]], np.float32)
rgb = np.stack([np.interp(z, zs, cols[:, kk]) for kk in range(3)], axis=-1)
bg = Image.fromarray(np.clip(rgb * shade[..., None], 0, 255).astype(np.uint8), "RGB").convert("RGBA")
def p2px(pt): return ((pt[0] - (cx - half)) * scale, (pt[1] - (cy - half)) * scale)
over = Image.new("RGBA", (imgN, imgN), (0, 0, 0, 0)); od = ImageDraw.Draw(over)
for tri, col in ((main_tris, (92, 152, 200, 200)), (patch_tris, (108, 186, 170, 220)), (thin_tris, (110, 160, 195, 200))):
    for a, b, c in tri: od.polygon([p2px(a), p2px(b), p2px(c)], fill=col)
img = Image.alpha_composite(bg, over); dr = ImageDraw.Draw(img)
for tri, col in ((main_tris, (30, 60, 85, 255)), (patch_tris, (15, 90, 75, 255)), (thin_tris, (30, 60, 85, 255))):
    for a, b, c in tri:
        pa, pb, pc = p2px(a), p2px(b), p2px(c); dr.line([pa, pb, pb, pc, pc, pa], fill=col, width=1)
for pt in inner_pts:
    x, y = p2px(pt); dr.ellipse([x - 3, y - 3, x + 3, y + 3], fill=(90, 235, 220, 255), outline=(20, 20, 20, 255))
for p in plans:
    for pt in (p["A"], p["B"]):
        x, y = p2px(pt); dr.ellipse([x - 5, y - 5, x + 5, y + 5], fill=(255, 225, 70, 255), outline=(20, 20, 20, 255))
    dr.line([p2px(p["A"]), p2px(p["B"])], fill=(255, 225, 70, 255), width=3)
dr.rectangle([0, 0, imgN, 40], fill=(20, 24, 28, 235))
dr.text((8, 4), "REAL SNAPSHOT LOCAL WELD: %d junctions, main kept %d tris, removed %d, patch %d, thin kept %d" % (len(plans), len(main_tris), len(removed_ids), len(patch_tris), len(thin_tris)), fill=(235, 235, 220))
dr.text((8, 20), "blue=main/original stock thin triangles, teal=patch fan, yellow=shared seam edge, cyan=reused main hole vertices", fill=(220, 225, 235))
img.convert("RGB").save(out_png); print("saved", out_png)
