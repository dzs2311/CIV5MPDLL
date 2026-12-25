# Offline top-down preview of the Great River lab output (no game, no GPU).
# usage: render_preview.py <name_prefix> <out.png> [dump.json] [focus] [half_world] [scale]
#   focus: junction | mouth | source | x,y   (default junction)
import json, struct, os, sys, math
import numpy as np
from PIL import Image, ImageDraw

dst = os.path.join(os.environ.get("TEMP", "."), "gr_test4")
name = sys.argv[1] if len(sys.argv) > 1 else "lab"
outname = sys.argv[2] if len(sys.argv) > 2 else name + ".png"
jsonname = sys.argv[3] if len(sys.argv) > 3 else "dump_%s.json" % name
focus = sys.argv[4] if len(sys.argv) > 4 else "junction"
half_world = float(sys.argv[5]) if len(sys.argv) > 5 else 130.0
scale = float(sys.argv[6]) if len(sys.argv) > 6 else 4.0
pre = os.path.join(dst, name)
d = json.load(open(os.path.join(dst, jsonname)))
meta = open(pre + "_meta.txt").read().split()
W, H = int(meta[0]), int(meta[1]); waterZ = float(meta[2]); ox, oy, sx, sy, sz = map(float, meta[3:8]); SX, SY = int(meta[8]), int(meta[9])
tmeta = open(pre + "_terrain_meta.txt").read().split(); cw, ch, st = int(tmeta[0]), int(tmeta[1]), int(tmeta[2]); tsx, tsy, tsz, tox, toy = map(float, tmeta[3:8])
th = np.fromfile(pre + "_terrain.bin", dtype="<u2").astype(np.float32).reshape(ch, cw)

mains = [p for p in d["paths"] if p["prio"] == 0]
conns = [p for p in d["paths"] if p["prio"] == 2]
if focus == "junction":
    if conns:
        cx, cy = conns[0]["pts"][-1][0], conns[0]["pts"][-1][1]
    else:
        pts = mains[0]["pts"]; cx, cy = pts[-1][0], pts[-1][1]
elif focus == "mouth":
    pts = mains[0]["pts"]; cx, cy = pts[-1][0], pts[-1][1]
elif focus == "source":
    pts = mains[0]["pts"]; cx, cy = pts[0][0], pts[0][1]
elif focus == "mid":
    pts = mains[0]["pts"]; mid = pts[len(pts) // 2]; cx, cy = mid[0], mid[1]
else:
    cx, cy = map(float, focus.split(","))

imgW, imgH = int(2 * half_world * scale), int(2 * half_world * scale)
xs = (cx - half_world) + (np.arange(imgW, dtype=np.float32) + 0.5) / scale
ys = (cy - half_world) + (np.arange(imgH, dtype=np.float32) + 0.5) / scale
fx = (xs + tox) / (tsx * st)
fy = (ys + toy) / (tsy * st)
c0 = np.floor(fx).astype(np.int32); r0 = np.floor(fy).astype(np.int32)
fc = (fx - c0)[None, :]; fr = (fy - r0)[:, None]
c0 = np.clip(c0, 0, cw - 2); r0 = np.clip(r0, 0, ch - 2)
h00 = th[r0][:, c0]; h10 = th[r0][:, c0 + 1]; h01 = th[r0 + 1][:, c0]; h11 = th[r0 + 1][:, c0 + 1]
z = ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) / 255.0 * tsz
dzdx = np.gradient(z, axis=1) * scale
dzdy = np.gradient(z, axis=0) * scale
shade = np.clip(0.95 - 2.6 * (dzdx * 0.55 + dzdy * 0.45), 0.55, 1.35)

zs = np.array([9.5, 10.7, 10.95, 11.25, 11.75, 12.05, 12.8], np.float32)
cols = np.array([[30, 62, 74], [46, 80, 84], [92, 94, 78], [150, 130, 96], [204, 182, 136], [136, 150, 96], [140, 156, 100]], np.float32)
rgb = np.stack([np.interp(z, zs, cols[:, k]) for k in range(3)], axis=-1)
rgb = np.clip(rgb * shade[..., None], 0, 255).astype(np.uint8)
img = Image.fromarray(rgb, "RGB").convert("RGBA")

def w2p(x, y):
    return ((x - (cx - half_world)) * scale, (y - (cy - half_world)) * scale)

# bank decals (tan)
ov = Image.new("RGBA", (imgW, imgH), (0, 0, 0, 0)); dd = ImageDraw.Draw(ov)
for dec in d["decals"]:
    r = dec["rect"]; vs = dec["verts"]
    for k in range(0, len(vs), 3):
        pts = []
        for v in vs[k:k + 3]:
            X = r[0] + v[0] * (r[2] - r[0]); Y = r[1] + v[1] * (r[3] - r[1])
            pts.append(w2p(X, Y))
        dd.polygon(pts, fill=(212, 188, 138, 110))
img = Image.alpha_composite(img, ov)

# water mesh (semi-transparent so the carved cross-section stays visible) + wireframe
vb = open(pre + "_mesh.bin", "rb").read(); ib = open(pre + "_mesh_idx.bin", "rb").read()
nv = len(vb) // 32; nfi = len(ib) // 4
verts = [struct.unpack_from("<8f", vb, i * 32) for i in range(nv)]
idx = struct.unpack("<%dI" % nfi, ib)
wov = Image.new("RGBA", (imgW, imgH), (0, 0, 0, 0)); wd = ImageDraw.Draw(wov)
for t in range(0, nfi, 3):
    a, b, c = idx[t], idx[t + 1], idx[t + 2]
    pts = [w2p(verts[q][0], verts[q][1]) for q in (a, b, c)]
    wd.polygon(pts, fill=(96, 158, 204, 185), outline=(205, 230, 248, 110))
img = Image.alpha_composite(img, wov)
dr = ImageDraw.Draw(img)
label = "%s  focus=%s  half=%.0f  verts=%d tris=%d  (offline, schematic)" % (name, focus, half_world, nv, nfi // 3)
dr.rectangle([0, 0, imgW, 22], fill=(20, 24, 28, 220))
dr.text((8, 4), label, fill=(235, 235, 220))
out = os.path.join(dst, outname)
img.convert("RGB").save(out)
print("saved", out, imgW, imgH, "centre", round(cx, 1), round(cy, 1), "paths", len(d["paths"]), "connectors", len(conns))
