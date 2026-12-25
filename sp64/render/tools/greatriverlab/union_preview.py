# Offline proof: turn the union of the water ribbons into ONE welded mesh.
# Rasterises the union of all water triangles at a fine grid, extracts the outer
# contour(s) with marching squares (skimage), adds interior points and Delaunay
# triangulates inside the region. No overlapping ribbons remain: one outline,
# shared vertices, every triangle inside the water.
# usage: union_preview.py <prefix> <out.png> <dump.json> [focus] [half_world]
import json, struct, os, sys, math
import numpy as np
from PIL import Image, ImageDraw
from scipy.spatial import Delaunay
from skimage import measure

dst = os.path.join(os.environ.get("TEMP", "."), "gr_test4")
name, outname, jsonname = sys.argv[1], sys.argv[2], sys.argv[3]
focus = sys.argv[4] if len(sys.argv) > 4 else "junction"
half_world = float(sys.argv[5]) if len(sys.argv) > 5 else 110.0
step = 0.25                      # world units per raster cell
pre = os.path.join(dst, name)
d = json.load(open(os.path.join(dst, jsonname)))
meta = open(pre + "_meta.txt").read().split(); W, H = int(meta[0]), int(meta[1]); waterZ = float(meta[2]); ox, oy, sx, sy, sz = map(float, meta[3:8])
tmeta = open(pre + "_terrain_meta.txt").read().split(); cw, ch, st = int(tmeta[0]), int(tmeta[1]), int(tmeta[2]); tsx, tsy, tsz, tox, toy = map(float, tmeta[3:8])
th = np.fromfile(pre + "_terrain.bin", dtype="<u2").astype(np.float32).reshape(ch, cw)

mains = [p for p in d["paths"] if p["prio"] == 0]; conns = [p for p in d["paths"] if p["prio"] == 2]
if focus == "junction" and conns: cx, cy = conns[0]["pts"][-1][0], conns[0]["pts"][-1][1]
elif focus == "mouth": cx, cy = mains[0]["pts"][-1][0], mains[0]["pts"][-1][1]
elif focus == "source": cx, cy = mains[0]["pts"][0][0], mains[0]["pts"][0][1]
else: cx, cy = map(float, focus.split(","))
N = int(round(2 * half_world / step))
def w2g(x, y): return ((x - (cx - half_world)) / step, (y - (cy - half_world)) / step)

vb = open(pre + "_mesh.bin", "rb").read(); ib = open(pre + "_mesh_idx.bin", "rb").read()
nv = len(vb) // 32; nfi = len(ib) // 4
verts = [struct.unpack_from("<8f", vb, i * 32) for i in range(nv)]
idx = struct.unpack("<%dI" % nfi, ib)

# 1. union coverage mask (supersampled 2x for cleaner contours)
images = Image.new("L", (N + 2, N + 2), 0); dd = ImageDraw.Draw(images)
for t in range(0, nfi, 3):
    pts = []
    for q in (idx[t], idx[t + 1], idx[t + 2]):
        gx, gy = w2g(verts[q][0], verts[q][1]); pts.append((gx + 1.0, gy + 1.0))
    dd.polygon(pts, fill=255)
mask = np.asarray(images) > 127
# 2. same union as signed-distance-ish smooth field: binary contour is fine at 0.25 world units
contours = measure.find_contours(mask.astype(np.float32), 0.5)
polys = []
for c in contours:
    if len(c) < 8: continue
    # c is (row, col) in mask pixel coords (padded by 1)
    xs = c[:, 1] - 1.0; ys = c[:, 0] - 1.0
    area = abs(np.sum(xs[:-1] * ys[1:] - xs[1:] * ys[:-1])) * 0.5
    if area < 4.0: continue
    pts = measure.approximate_polygon(c - 1.0, tolerance=1.15)   # simplify ~0.3 world units
    polys.append(pts)
print("contours", len(polys), "pts", [len(p) for p in polys])

# 3. points: boundary vertices + interior grid points well inside the mask
pts = []
for p in polys:
    for row, col in p[:-1]:
        pts.append((col, row))      # (x, y) in grid cells
spacing = 7
ys, xs = np.mgrid[spacing // 2:N:spacing, spacing // 2:N:spacing]
for gy, gx in zip(ys.ravel(), xs.ravel()):
    if 3 <= gx < N - 3 and 3 <= gy < N - 3 and mask[gy - 2:gy + 3, gx - 2:gx + 3].all():
        pts.append((gx + 0.5, gy + 0.5))
pts = np.array(pts, dtype=np.float64)
tri = Delaunay(pts)
simp = tri.simplices
# 4. keep triangles whose centroid is inside the mask and with real area
cent = pts[simp].mean(axis=1)
cxi = np.clip(np.round(cent[:, 0]).astype(int), 0, N + 1); cyi = np.clip(np.round(cent[:, 1]).astype(int), 0, N + 1)
inside = mask[cyi, cxi]
p0, p1, p2 = pts[simp[:, 0]], pts[simp[:, 1]], pts[simp[:, 2]]
area = 0.5 * np.abs((p1[:, 0] - p0[:, 0]) * (p2[:, 1] - p0[:, 1]) - (p2[:, 0] - p0[:, 0]) * (p1[:, 1] - p0[:, 1]))
keep = inside & (area > 0.35)
tris = simp[keep]
used = np.unique(tris)
print("points", len(pts), "kept triangles", len(tris), "used vertices", len(used), "out of", len(pts))

# 5. render on the terrain background
imgW = imgH = N
terrain_scale = N / (2 * half_world)
xs_w = (cx - half_world) + (np.arange(imgW, dtype=np.float32) + 0.5) / terrain_scale
ys_w = (cy - half_world) + (np.arange(imgH, dtype=np.float32) + 0.5) / terrain_scale
fx = (xs_w + tox) / (tsx * st); fy = (ys_w + toy) / (tsy * st)
c0 = np.clip(np.floor(fx).astype(np.int32), 0, cw - 2); r0 = np.clip(np.floor(fy).astype(np.int32), 0, ch - 2)
fc = (fx - np.floor(fx))[None, :]; fr = (fy - np.floor(fy))[:, None]
h00 = th[r0][:, c0]; h10 = th[r0][:, c0 + 1]; h01 = th[r0 + 1][:, c0]; h11 = th[r0 + 1][:, c0 + 1]
z = ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) / 255.0 * tsz
dzdx = np.gradient(z, axis=1) * terrain_scale; dzdy = np.gradient(z, axis=0) * terrain_scale
shade = np.clip(0.95 - 2.6 * (dzdx * 0.55 + dzdy * 0.45), 0.55, 1.35)
zs = np.array([9.5, 10.7, 10.95, 11.25, 11.75, 12.05, 12.8], np.float32)
cols = np.array([[30, 62, 74], [46, 80, 84], [92, 94, 78], [150, 130, 96], [204, 182, 136], [136, 150, 96], [140, 156, 100]], np.float32)
rgb = np.stack([np.interp(z, zs, cols[:, k]) for k in range(3)], axis=-1)
bg = Image.fromarray(np.clip(rgb * shade[..., None], 0, 255).astype(np.uint8), "RGB").convert("RGBA")
# water fill from the SAME triangles (opaque-ish so no terrain leaks through seams)
wat = Image.new("RGBA", (N, N), (0, 0, 0, 0)); wd = ImageDraw.Draw(wat)
for a, b, c in tris:
    p = [tuple(pts[q]) for q in (a, b, c)]
    wd.polygon(p, fill=(96, 158, 204, 205))
out = Image.alpha_composite(bg, wat)
dr = ImageDraw.Draw(out)
# wireframe: only interior edges (shared by 2 kept triangles), thin; boundary drawn thicker
edges = {}
for a, b, c in tris:
    for u, v in ((a, b), (b, c), (c, a)):
        k = (min(u, v), max(u, v)); edges[k] = edges.get(k, 0) + 1
for (u, v), cnt in edges.items():
    p = [tuple(pts[u]), tuple(pts[v])]
    dr.line(p, fill=(185, 215, 235, 110) if cnt > 1 else (245, 235, 120, 230), width=1 if cnt > 1 else 2)
out = Image.alpha_composite(bg, out)
dr = ImageDraw.Draw(out)
dr.rectangle([0, 0, N, 22], fill=(20, 24, 28, 230))
dr.text((8, 4), "%s WELDED union mesh  boundary=%d interior=%d tris=%d  (yellow=outer boundary)" % (name, sum(len(p) - 1 for p in polys), len(pts), len(tris)), fill=(235, 235, 220))
opath = os.path.join(dst, outname); out.convert("RGB").save(opath)
print("saved", opath, N, N)
