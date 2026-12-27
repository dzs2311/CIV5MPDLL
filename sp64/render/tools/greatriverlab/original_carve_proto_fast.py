# original_carve_proto_fast.py -- vectorised original two-pass carve prototype on the
# REAL river snapshot of the 16:37 run (v72 mod). Renders before/after around chosen tiles.
import json, os, math
import numpy as np
from PIL import Image, ImageDraw

mod = r"E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 72)\DLL\SP64"
outdir = os.path.join(os.environ.get("TEMP", "."), "gr_carve_proto"); os.makedirs(outdir, exist_ok=True)
snap = json.load(open(os.path.join(mod, "river-snapshot-latest.json")))
st = int(snap["stride"]); SX, SY = int(snap["samplesX"]), int(snap["samplesY"]); cw = (SX + st - 1) // st; ch = (SY + st - 1) // st
th = np.fromfile(os.path.join(mod, "river-snapshot-latest.bin"), dtype="<u2")[:cw * ch].astype(np.float32).reshape(ch, cw)
sx, sy, sz, ox, oy = snap["sx"], snap["sy"], snap["sz"], snap["ox"], snap["oy"]; wz = snap["waterZ"]
bump_world = (0.05 / 3.0) * (65535.0 / 255.0) * sz
FEATHER = 15.0
print("bump_world=%.4f feather=%.1f paths=%d" % (bump_world, FEATHER, len(snap["paths"])))

# segments from the priority-0 main stems
segs = []
for p in snap["paths"]:
    if p.get("prio", 0) != 0: continue
    pts = p["pts"]
    for i in range(len(pts) - 1):
        a, b = pts[i], pts[i + 1]
        segs.append((a[0], a[1], b[0], b[1], a[2], b[2], a[3], b[3], a[4], b[4], a[5], b[5]))
segs = np.array(segs, np.float64)
print("main segments:", len(segs))
AX, AY, BX, BY, SA, SB, ZA, ZB, LFA, LFB, RFA, RFB = [segs[:, k] for k in range(12)]
DX = BX - AX; DY = BY - AY; L2 = DX * DX + DY * DY; LEN = np.sqrt(L2)
NX = -DY / LEN; NY = DX / LEN
print("path bbox x[%.0f..%.0f] y[%.0f..%.0f]" % (AX.min(), BX.max(), AY.min(), BY.max()))

def sample_z(xs, ys):
    fx = np.clip((xs + ox) / (sx * st), 0, cw - 1.001)
    fy = np.clip((ys + oy) / (sy * st), 0, ch - 1.001)
    c0 = np.floor(fx).astype(np.int32); r0 = np.floor(fy).astype(np.int32)
    fc = fx - c0; fr = fy - r0
    h00 = th[r0, c0]; h10 = th[r0, c0 + 1]; h01 = th[r0 + 1, c0]; h11 = th[r0 + 1, c0 + 1]
    return ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) * sz / 255.0

def carve_view(cx, cy, half, N):
    scale = N / (2.0 * half)
    xs = (cx - half) + (np.arange(N, dtype=np.float64) + 0.5) / scale
    ys = (cy - half) + (np.arange(N, dtype=np.float64) + 0.5) / scale
    XX, YY = np.meshgrid(xs, ys)
    old = sample_z(XX, YY)
    new = old.copy(); wmap = np.zeros((N, N), np.float32)
    pad = 8.0 * 1.0 + FEATHER + 4.0
    for k in range(len(segs)):
        x0 = min(AX[k], BX[k]) - pad; x1 = max(AX[k], BX[k]) + pad
        y0 = min(AY[k], BY[k]) - pad; y1 = max(AY[k], BY[k]) + pad
        if x1 < cx - half or x0 > cx + half or y1 < cy - half or y0 > cy + half: continue
        c0 = max(0, int((x0 - (cx - half)) * scale)); c1 = min(N - 1, int((x1 - (cx - half)) * scale) + 1)
        r0 = max(0, int((y0 - (cy - half)) * scale)); r1 = min(N - 1, int((y1 - (cy - half)) * scale) + 1)
        if c1 < c0 or r1 < r0: continue
        px = XX[r0:r1 + 1, c0:c1 + 1]; py = YY[r0:r1 + 1, c0:c1 + 1]
        t = ((px - AX[k]) * DX[k] + (py - AY[k]) * DY[k]) / max(L2[k], 1e-12)
        tc = np.clip(t, 0.0, 1.0)
        qx = AX[k] + tc * DX[k]; qy = AY[k] + tc * DY[k]
        lat = (px - qx) * NX[k] + (py - qy) * NY[k]
        sc = SA[k] + (SB[k] - SA[k]) * tc
        lf = LFA[k] + (LFB[k] - LFA[k]) * tc; rf = RFA[k] + (RFB[k] - RFA[k]) * tc
        halfw = np.where(lat >= 0, 8.0 * sc * lf, 8.0 * sc * rf)
        ad = np.abs(lat)
        mask = ad <= halfw + FEATHER
        if not mask.any(): continue
        w = np.where(ad <= halfw, 1.0, 1.0 - (ad - halfw) / FEATHER)
        target = ZA[k] + (ZB[k] - ZA[k]) * tc
        cand = old[r0:r1 + 1, c0:c1 + 1] * (1 - w) + (target - bump_world) * w
        sub = new[r0:r1 + 1, c0:c1 + 1]; ws = wmap[r0:r1 + 1, c0:c1 + 1]
        upd = mask & (w > ws)
        sub[upd] = cand[upd]; ws[upd] = w[upd]
    return old, new, wmap

def col(z):
    zmin, zmax = 9.0, 13.5
    t = np.clip((z - zmin) / (zmax - zmin), 0, 1)
    return np.stack([40 + 190 * t, 90 + 110 * t, 80 + 40 * t], axis=-1).astype(np.uint8)

def render(name, cx, cy, half, N=700):
    old, new, wmap = carve_view(cx, cy, half, N)
    A = Image.fromarray(col(old), "RGB"); B = Image.fromarray(col(new), "RGB")
    out = Image.new("RGB", (N * 2 + 6, N + 24), (20, 24, 28)); out.paste(A, (0, 24)); out.paste(B, (N + 6, 24))
    dr = ImageDraw.Draw(out)
    dr.text((8, 6), "BEFORE snapshot terrain (%.0f,%.0f) half %.0f" % (cx, cy, half), fill=(235, 235, 220))
    dr.text((N + 14, 6), "AFTER original-style carve: band target-%.2f, feather %.0f" % (bump_world, FEATHER), fill=(235, 235, 220))
    p = os.path.join(outdir, name); out.save(p)
    dz = old - new
    print("%s changed px=%d max drop=%.2f mean drop(band)=%.2f old z[%.2f..%.2f] new z[%.2f..%.2f]" % (name, int((wmap > 0).sum()), float(dz.max()), float(dz[dz > 0.01].mean()) if (dz > 0.01).any() else 0.0, float(old.min()), float(old.max()), float(new.min()), float(new.max())))

def tile_center(tx, ty):
    hx = tx - (ty >> 1)
    return hx * 64 + ty * 32 + 32 - ox, ((ty * 64 + 128) * sy) - oy
# three views: chain 1 mouth area (38,24), chain 2 middle (85,37), chain 3 (38,51)
for i, (tx, ty) in enumerate([(38, 24), (85, 37), (38, 51)]):
    cx, cy = tile_center(tx, ty)
    render("real_carve_t%d_%d.png" % (tx, ty), cx, cy, 90)
