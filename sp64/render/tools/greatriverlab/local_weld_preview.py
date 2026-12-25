# Offline LOCAL WELD prototype (v2): multiple tributaries on one main ribbon + source.
#  - main ribbon: only the bank triangles inside each junction window are removed;
#    each hole is filled by a fan patch using main's own hole-boundary vertices
#  - every tributary: dock-side stations 0..k-1 dropped, ring k snapped to two
#    shared main-bank vertices A,B; shared edge A-B belongs to the patch and the
#    first kept thin triangle; upstream thin stations unchanged
#  - source: main ring 0 is the shared seam; the source thin chain's ring k is
#    snapped onto main ring 0; upstream thin stations unchanged (main never cut)
# usage: local_weld_preview.py <prefix> <out.png> <dump_all.json> [half_world]
import json, os, sys, math
import numpy as np
from PIL import Image, ImageDraw

dst = os.path.join(os.environ.get("TEMP", "."), "gr_test4")
name, outname, jsonname = sys.argv[1], sys.argv[2], sys.argv[3]
half_arg = float(sys.argv[4]) if len(sys.argv) > 4 else 0.0
pre = os.path.join(dst, name)
d = json.load(open(os.path.join(dst, jsonname)))
meta = open(pre + "_meta.txt").read().split(); waterZ = float(meta[2]); ox, oy, sx, sy, sz = map(float, meta[3:8])
tmeta = open(pre + "_terrain_meta.txt").read().split(); cw, ch, st = int(tmeta[0]), int(tmeta[1]), int(tmeta[2]); tsx, tsy, tsz, tox, toy = map(float, tmeta[3:8])
th = np.fromfile(pre + "_terrain.bin", dtype="<u2").astype(np.float32).reshape(ch, cw)
HW = 11.0

def banks(pts):
    C = np.array([[p[0], p[1]] for p in pts], np.float64)
    sc = np.array([p[2] for p in pts]); lf = np.array([p[4] for p in pts]); rf = np.array([p[5] for p in pts])
    n = len(C); N = np.zeros((n, 2))
    for i in range(n):
        a = C[max(0, i - 1)]; b = C[min(n - 1, i + 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]; Ln = math.hypot(dx, dy) or 1.0
        N[i] = (-dy / Ln, dx / Ln)
    return C, N, C + N * (HW * sc * lf)[:, None], C - N * (HW * sc * rf)[:, None]

def oriented(T, near):
    TC = np.array([[p[0], p[1]] for p in T["pts"]])
    if np.linalg.norm(TC[-1] - near) < np.linalg.norm(TC[0] - near):
        return {"pts": list(reversed(T["pts"]))}
    return T

P = d["paths"]
main = [p for p in P if p["prio"] == 0][0]
conns = [p for p in P if p["prio"] == 2]
thins = [p for p in P if p["prio"] == 3]
MC, MN, ML, MR = banks(main["pts"])
plans = []; used_thin = set(); removed_ids = set(); patch_tris = []; thin_tris = []; shared_pts = []; inner_pts = []
for conn in conns:
    c0 = np.array(conn["pts"][0][:2])
    # nearest unused thin chain dock end
    cand = []
    for ti, T in enumerate(thins):
        if ti in used_thin: continue
        TC = np.array([[p[0], p[1]] for p in T["pts"]])
        d0 = min(np.linalg.norm(TC[0] - c0), np.linalg.norm(TC[-1] - c0))
        cand.append((d0, ti))
    if not cand: continue
    d0, ti = min(cand); used_thin.add(ti)
    T = oriented(thins[ti], c0)
    TC, TN, TLb, TRb = banks(T["pts"])
    k = 2
    seamL, seamR = TLb[k], TRb[k]; seamC = 0.5 * (seamL + seamR); seamW = np.linalg.norm(seamL - seamR)
    dm = np.linalg.norm(MC - seamC, axis=1); mi = int(np.argmin(dm))
    side = 1 if np.dot(seamC - MC[mi], MN[mi]) >= 0 else -1
    Bnd = ML if side > 0 else MR
    best = None
    for kwin in range(4, 11):
        for m0 in range(max(0, mi - 14), min(len(MC) - kwin - 1, mi + 8)):
            m1 = m0 + kwin; A, Bp = Bnd[m0], Bnd[m1]
            chord = np.linalg.norm(Bp - A)
            score = 2.0 * np.linalg.norm(0.5 * (A + Bp) - seamC) + 2.0 * abs(chord - seamW)
            if best is None or score < best[0]: best = (score, m0, m1)
    _, m0, m1 = best
    A, Bp = Bnd[m0], Bnd[m1]
    if np.linalg.norm(seamL - A) + np.linalg.norm(seamR - Bp) <= np.linalg.norm(seamL - Bp) + np.linalg.norm(seamR - A):
        thinL_k, thinR_k = A, Bp
    else:
        thinL_k, thinR_k = Bp, A
    # remove the bank triangles in the window
    for j in range(m0, m1):
        removed_ids.add(2 * j + (1 if side > 0 else 0))
    # fill hole: fan from A along inner boundary to Bp
    if side > 0:
        inner = [A]
        for j in range(m0, m1): inner.append(MR[j + 1]); inner.append(ML[j + 1])
    else:
        inner = [A]
        for j in range(m0, m1): inner.append(ML[j]); inner.append(MR[j + 1])
    inner[-1] = Bp
    for i in range(1, len(inner) - 1): patch_tris.append((inner[0], inner[i], inner[i + 1]))
    # kept thin stations k..end
    tl = [thinL_k] + list(TLb[k + 1:]); tr = [thinR_k] + list(TRb[k + 1:])
    for i in range(len(tl) - 1): thin_tris.append((tl[i], tr[i], tr[i + 1])); thin_tris.append((tl[i], tr[i + 1], tl[i + 1]))
    shared_pts += [A, Bp]; inner_pts += inner[1:-1]
    plans.append(("mid", k, seamW, m0, m1, side, np.linalg.norm(Bp - A), len(tl), len(patch_tris), A, Bp))

# source: any unused thin chain whose dock end is near a main endpoint.
# The main ribbon's leafExtension front loop extends upstream along the thin river
# and turns back (a hairpin overlapping the thin ribbon). For a local weld the main
# ribbon must start at a station just downstream of that turn: discard main stations
# 0..mcut-1, make main ring mcut the shared seam, snap the thin ring k onto it and
# keep the thin stations upstream of k. Then main goes downstream and thin goes
# upstream: no overlapping triangles.
main_start = 0
nM = len(MC)
for ti, T in enumerate(thins):
    if ti in used_thin: continue
    TC0 = np.array([[p[0], p[1]] for p in T["pts"]])
    de = [(min(np.linalg.norm(TC0[0] - MC[0]), np.linalg.norm(TC0[-1] - MC[0])), 0),
          (min(np.linalg.norm(TC0[0] - MC[-1]), np.linalg.norm(TC0[-1] - MC[-1])), len(MC) - 1)]
    de.sort(); distEnd, endi = de[0]
    if distEnd > 40.0 or endi != 0: continue
    used_thin.add(ti)
    T = oriented(thins[ti], MC[endi])
    TC, TN, TLb, TRb = banks(T["pts"])
    # candidate main stations past the hairpin: distance to the mouth keeps decreasing
    cand = []
    for i in range(4, min(nM - 20, 240)):
        ok = True
        dpl = np.linalg.norm(MC[-1] - MC[i])
        for j in range(1, 12):
            d2 = np.linalg.norm(MC[-1] - MC[i + j])
            if d2 >= dpl: ok = False; break
            dpl = d2
        # the stations must also be at normal spacing (not the clustered hairpin
        # tail where main stations sit 0.1-0.6 units apart and sliver triangles
        # fold over each other)
        if ok:
            for j in range(0, 10):
                if np.linalg.norm(MC[i + j + 1] - MC[i + j]) < 1.15: ok = False; break
        if ok: cand.append(i)
    if not cand: continue
    best = None
    for i in cand:
        wM = np.linalg.norm(ML[i] - MR[i])
        for k in range(1, len(TC) - 4):
            wT = np.linalg.norm(TLb[k] - TRb[k])
            # prefer a seam close to the dock (small k) and a main start not far after the turn
            score = abs(wM - wT) + 0.02 * (i - min(cand)) + 0.03 * k
            if best is None or score < best[0]: best = (score, i, k)
    _, mcut, k = best
    main_start = max(main_start, mcut)
    # main runs downstream, the kept thin stations run upstream: their bank sides
    # can be opposite. Map thin ring k onto main ring mcut without crossing.
    if np.linalg.norm(TLb[k] - ML[mcut]) + np.linalg.norm(TRb[k] - MR[mcut]) <= np.linalg.norm(TLb[k] - MR[mcut]) + np.linalg.norm(TRb[k] - ML[mcut]):
        tl0, tr0 = ML[mcut], MR[mcut]
    else:
        tl0, tr0 = MR[mcut], ML[mcut]
    tl = [tl0] + list(TLb[k + 1:]); tr = [tr0] + list(TRb[k + 1:])
    for i in range(len(tl) - 1): thin_tris.append((tl[i], tr[i], tr[i + 1])); thin_tris.append((tl[i], tr[i + 1], tl[i + 1]))
    shared_pts += [ML[mcut], MR[mcut]]
    plans.append(("source", k, np.linalg.norm(TLb[k] - TRb[k]), mcut, mcut, 0, np.linalg.norm(ML[mcut] - MR[mcut]), len(tl), 0, ML[mcut], MR[mcut]))

# main triangles (unmodified formula), from main_start (source seam) on, minus removed bank triangles
main_tris = []
for i in range(main_start, len(MC) - 1):
    if (2 * i) not in removed_ids: main_tris.append((ML[i], MR[i], MR[i + 1]))
    if (2 * i + 1) not in removed_ids: main_tris.append((ML[i], MR[i + 1], ML[i + 1]))
print("plans:", [(p[0], "k=%d" % p[1], "seamW=%.2f" % p[2], "main[%d..%d]" % (p[3], p[4]), "side=%s" % ("L" if p[5] > 0 else ("R" if p[5] < 0 else "-")), "chord=%.2f" % p[6], "thin stations=%d" % p[7], "patch tris=%d" % p[8]) for p in plans])
print("main kept %d tris, removed %d; patch %d tris; thin kept %d tris" % (len(main_tris), len(removed_ids), len(patch_tris), len(thin_tris)))
if not plans: raise SystemExit("nothing welded")
if half_arg > 0: half = half_arg
elif len(conns) >= 2: half = 290.0
else: half = 110.0
cx, cy = (np.array([p[9] for p in plans]).mean(axis=0) + np.array([p[10] for p in plans]).mean(axis=0)) * 0.5
imgN = 1000 if half < 150 else 1400
scale = imgN / (2 * half); imgW = imgH = imgN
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
for tri, col in ((main_tris, (92, 152, 200, 200)), (patch_tris, (108, 186, 170, 220)), (thin_tris, (92, 152, 200, 200))):
    for a, b, c in tri: od.polygon([p2px(a), p2px(b), p2px(c)], fill=col)
img = Image.alpha_composite(bg, over); dr = ImageDraw.Draw(img)
for tri, col, wd in ((main_tris, (30, 60, 85, 255), 1), (patch_tris, (15, 90, 75, 255), 1), (thin_tris, (30, 60, 85, 255), 1)):
    for a, b, c in tri:
        pa, pb, pc = p2px(a), p2px(b), p2px(c)
        dr.line([pa, pb, pb, pc, pc, pa], fill=col, width=wd)
for pt in inner_pts:
    x, y = p2px(pt); dr.ellipse([x - 3, y - 3, x + 3, y + 3], fill=(90, 235, 220, 255), outline=(20, 20, 20, 255))
for pi, p in enumerate(plans):
    for pt in (p[9], p[10]):
        x, y = p2px(pt); dr.ellipse([x - 5, y - 5, x + 5, y + 5], fill=(255, 225, 70, 255), outline=(20, 20, 20, 255))
    dr.line([p2px(p[9]), p2px(p[10])], fill=(255, 225, 70, 255), width=3)
dr.rectangle([0, 0, imgW, 40], fill=(20, 24, 28, 235))
dr.text((8, 4), "LOCAL WELD %s: main kept %d tris, removed %d, patch %d tris, thin kept %d tris, junctions %d" % (name, len(main_tris), len(removed_ids), len(patch_tris), len(thin_tris), len(plans)), fill=(235, 235, 220))
dr.text((8, 20), "blue=main/thin original triangles, teal=patch fan, yellow=shared seam edge/vertices, cyan=reused main hole vertices", fill=(220, 225, 235))
opath = os.path.join(dst, outname); img.convert("RGB").save(opath); print("saved", opath)
