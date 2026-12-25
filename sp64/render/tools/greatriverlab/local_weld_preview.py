# Offline LOCAL WELD prototype: keep the main ribbon and the thin river as they are
# except for one small window at the junction.
#  - thin river: stations k..end kept (upstream part); its dock-side ring k becomes
#    the seam and is set to the two shared main-bank vertices A, B
#  - main ribbon: the local bank triangles between A and B are removed; the hole is
#    filled by a fan strip whose boundary vertices are main's own vertices
#  - shared edge A-B is used by one patch triangle and the first thin triangle
# usage: local_weld_preview.py <prefix> <out.png> <dump.json> [half_world]
import json, struct, os, sys, math
import numpy as np
from PIL import Image, ImageDraw

dst = os.path.join(os.environ.get("TEMP", "."), "gr_test4")
name, outname, jsonname = sys.argv[1], sys.argv[2], sys.argv[3]
half_world = float(sys.argv[4]) if len(sys.argv) > 4 else 110.0
pre = os.path.join(dst, name)
d = json.load(open(os.path.join(dst, jsonname)))
meta = open(pre + "_meta.txt").read().split(); W, H = int(meta[0]), int(meta[1]); waterZ = float(meta[2]); ox, oy, sx, sy, sz = map(float, meta[3:8])
tmeta = open(pre + "_terrain_meta.txt").read().split(); cw, ch, st = int(tmeta[0]), int(tmeta[1]), int(tmeta[2]); tsx, tsy, tsz, tox, toy = map(float, tmeta[3:8])
th = np.fromfile(pre + "_terrain.bin", dtype="<u2").astype(np.float32).reshape(ch, cw)
HW = 11.0   # kRibbonHalfWidth

def banks(pts):
    C = np.array([[p[0], p[1]] for p in pts], np.float64)
    sc = np.array([p[2] for p in pts]); lf = np.array([p[4] for p in pts]); rf = np.array([p[5] for p in pts])
    n = len(C); N = np.zeros((n, 2))
    for i in range(n):
        a = C[max(0, i - 1)]; b = C[min(n - 1, i + 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]; L = math.hypot(dx, dy) or 1.0
        N[i] = (-dy / L, dx / L)
    Lb = C + N * (HW * sc * lf)[:, None]; Rb = C - N * (HW * sc * rf)[:, None]
    return C, N, Lb, Rb

P = d["paths"]
main = [p for p in P if p["prio"] == 0][0]
conns = [p for p in P if p["prio"] == 2]
thins = [p for p in P if p["prio"] == 3]
if not conns or not thins: raise SystemExit("scenario needs a connector and a thin chain")
conn = conns[0]
c0 = np.array(conn["pts"][0][:2])
# thin chain: make index 0 the dock end (nearest the connector start)
T = thins[0]; TC = np.array([[p[0], p[1]] for p in T["pts"]])
if np.linalg.norm(TC[-1] - c0) < np.linalg.norm(TC[0] - c0):
    T = {"prio": T["prio"], "bank": T["bank"], "pts": list(reversed(T["pts"]))}
MC, MN, ML, MR = banks(main["pts"])
TC, TN, TLb, TRb = banks(T["pts"])

# seam at thin station k (discard dock-side stations 0..k-1); ring k is re-used as A,B
k = 2
seamL, seamR = TLb[k], TRb[k]; seamC = 0.5 * (seamL + seamR); seamW = np.linalg.norm(seamL - seamR)
# nearest main station to the seam centre
dm = np.linalg.norm(MC - seamC, axis=1); mi = int(np.argmin(dm))
sideVec = seamC - MC[mi]; side = 1 if np.dot(sideVec, MN[mi]) >= 0 else -1
Bnd = ML if side > 0 else MR
# choose a local window [m0..m1] on that bank whose chord best matches the seam ring
best = None
for kwin in range(4, 10):
    for m0 in range(max(0, mi - 12), min(len(MC) - kwin - 1, mi + 7)):
        m1 = m0 + kwin; A, Bp = Bnd[m0], Bnd[m1]
        chord = np.linalg.norm(Bp - A)
        score = 2.0 * np.linalg.norm(0.5 * (A + Bp) - seamC) + 2.0 * abs(chord - seamW)
        if best is None or score < best[0]: best = (score, m0, m1)
_, m0, m1 = best
A, Bp = Bnd[m0], Bnd[m1]
# map thin station k banks to A,B (avoid twist)
if np.linalg.norm(seamL - A) + np.linalg.norm(seamR - Bp) <= np.linalg.norm(seamL - Bp) + np.linalg.norm(seamR - A):
    thinL_k, thinR_k = A, Bp
else:
    thinL_k, thinR_k = Bp, A

# 1) main triangles, removing the window's bank triangles
main_tris = []
removed = 0
for i in range(len(MC) - 1):
    t1 = (ML[i], MR[i], MR[i + 1]); t2 = (ML[i], MR[i + 1], ML[i + 1])
    drop1 = (side < 0 and m0 <= i < m1)   # right bank edge belongs to T1
    drop2 = (side > 0 and m0 <= i < m1)   # left bank edge belongs to T2
    if not drop1: main_tris.append(t1)
    else: removed += 1
    if not drop2: main_tris.append(t2)
    else: removed += 1

# 2) patch fan: inner zigzag of the hole, anchored at A
if side > 0:
    inner = [A]
    for j in range(m0, m1): inner.append(MR[j + 1]); inner.append(ML[j + 1])
else:
    inner = [A]
    for j in range(m0, m1): inner.append(ML[j]); inner.append(MR[j + 1])
# last point should be Bp
inner[-1] = Bp
patch_tris = []
for i in range(1, len(inner) - 1):
    patch_tris.append((inner[0], inner[i], inner[i + 1]))

# 3) thin ribbon: stations k..end kept; station k = (thinL_k, thinR_k)
tl = [thinL_k] + list(TLb[k + 1:]); tr = [thinR_k] + list(TRb[k + 1:])
thin_tris = []
for i in range(len(tl) - 1):
    thin_tris.append((tl[i], tr[i], tr[i + 1])); thin_tris.append((tl[i], tr[i + 1], tl[i + 1]))

print("seam station k=%d width=%.2f; main window [%d..%d] side=%s chord=%.2f; main kept=%d removed=%d; patch tris=%d; thin stations kept=%d tris=%d" % (
    k, seamW, m0, m1, "L" if side > 0 else "R", np.linalg.norm(Bp - A), len(main_tris), removed, len(patch_tris), len(tl), len(thin_tris)))
# 4) render
cx, cy = 0.5 * (A + Bp)
half = half_world; scale = 1000.0 / (2 * half); imgW = imgH = 1000
xs = (cx - half) + (np.arange(imgW, dtype=np.float32) + 0.5) / scale
ys = (cy - half) + (np.arange(imgH, dtype=np.float32) + 0.5) / scale
fx = (xs + tox) / (tsx * st); fy = (ys + toy) / (tsy * st)
c0i = np.clip(np.floor(fx).astype(np.int32), 0, cw - 2); r0i = np.clip(np.floor(fy).astype(np.int32), 0, ch - 2)
fc = (fx - np.floor(fx))[None, :]; fr = (fy - np.floor(fy))[:, None]
h00 = th[r0i][:, c0i]; h10 = th[r0i][:, c0i + 1]; h01 = th[r0i + 1][:, c0i]; h11 = th[r0i + 1][:, c0i + 1]
z = ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) / 255.0 * tsz
dzdx = np.gradient(z, axis=1) * scale; dzdy = np.gradient(z, axis=0) * scale
shade = np.clip(0.95 - 2.6 * (dzdx * 0.55 + dzdy * 0.45), 0.55, 1.35)
zs = np.array([9.5, 10.7, 10.95, 11.25, 11.75, 12.05, 12.8], np.float32)
cols = np.array([[30, 62, 74], [46, 80, 84], [92, 94, 78], [150, 130, 96], [204, 182, 136], [136, 150, 96], [140, 156, 100]], np.float32)
rgb = np.stack([np.interp(z, zs, cols[:, kk]) for kk in range(3)], axis=-1)
bg = Image.fromarray(np.clip(rgb * shade[..., None], 0, 255).astype(np.uint8), "RGB").convert("RGBA")
def p2px(pt): return ((pt[0] - (cx - half)) * scale, (pt[1] - (cy - half)) * scale)
over = Image.new("RGBA", (imgW, imgH), (0, 0, 0, 0)); od = ImageDraw.Draw(over)
for tri, col in ((main_tris, (92, 152, 200, 200)), (patch_tris, (108, 186, 170, 215)), (thin_tris, (92, 152, 200, 200))):
    for a, b, c in tri:
        od.polygon([p2px(a), p2px(b), p2px(c)], fill=col)
img = Image.alpha_composite(bg, over); dr = ImageDraw.Draw(img)
for tri, col in ((main_tris, (30, 60, 85, 255)), (patch_tris, (15, 90, 75, 255)), (thin_tris, (30, 60, 85, 255))):
    for a, b, c in tri:
        pa, pb, pc = p2px(a), p2px(b), p2px(c)
        dr.line([pa, pb, pb, pc, pc, pa], fill=col, width=1)
# shared seam vertices A,B and other reused main hole vertices
for i, pt in enumerate(inner):
    x, y = p2px(pt)
    r = 5 if i in (0, len(inner) - 1) else 3
    dr.ellipse([x - r, y - r, x + r, y + r], fill=(255, 225, 70, 255) if i in (0, len(inner) - 1) else (90, 235, 220, 255), outline=(20, 20, 20, 255))
# shared edge A-B highlighted
dr.line([p2px(A), p2px(Bp)], fill=(255, 225, 70, 255), width=3)
dr.rectangle([0, 0, imgW, 40], fill=(20, 24, 28, 235))
dr.text((8, 4), "LOCAL WELD %s: main kept %d tris, removed %d, patch %d tris, thin kept stations %d (%d tris)" % (name, len(main_tris), removed, len(patch_tris), len(tl), len(thin_tris)), fill=(235, 235, 220))
dr.text((8, 20), "blue=main/thin original triangles, teal=patch, yellow=shared edge A-B + seam vertices, cyan=main hole boundary vertices reused", fill=(220, 225, 235))
opath = os.path.join(dst, outname); img.convert("RGB").save(opath); print("saved", opath)
