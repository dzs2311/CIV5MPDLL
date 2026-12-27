# original_carve_proto.py
# Offline prototype of the ORIGINAL two-pass river carve (exe 0x62E3C0/0x6324B0/0x6326E0),
# applied to the real snapshot terrain of the 23:52 run.
#
# What the decompilation gave us:
#   pass 1 (0x6324B0): inside the river band (left/right bank curves), terrain height :=
#                      the river's water-level profile (blend weight w = 1);
#   pass 2 (0x6326E0): lower only: new = old*(1-w) + (target - bump)*w, with
#                      bump = sin(w2*pi/2) * 0.05/3   (normalized height units),
#                      w = 0 on the outer offset curve (bank + 15 world units) and 1 on the bank.
# In world units: normalized height 1.0 = 65535/255 * 0.2 = 51.4 world units (m_fScale = 0.2),
# so bump_max = 0.05/3 * 51.4 = 0.8567 world units.
#
# This prototype combines pass1+pass2 (inside band: target - bump) and renders the terrain
# before/after around two river spots. It is NOT wired into the game; it is the reference
# picture for re-implementing CarveChannel in srv_greatriver.h in the original's shape.
import json, os, math, sys
import numpy as np
from PIL import Image, ImageDraw

mod = r"E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 71)\DLL\SP64"
outdir = os.path.join(os.environ.get("TEMP", "."), "gr_carve_proto"); os.makedirs(outdir, exist_ok=True)
SNAP_JSON = os.path.join(mod, "river-snapshot-latest.json")
SNAP_BIN = os.path.join(mod, "river-snapshot-latest.bin")
SYNTHETIC = not (os.path.exists(SNAP_JSON) and os.path.exists(SNAP_BIN))
if not SYNTHETIC:
    snap = json.load(open(SNAP_JSON))
    st = int(snap["stride"]); SX, SY = int(snap["samplesX"]), int(snap["samplesY"]); cw = (SX + st - 1) // st; ch = (SY + st - 1) // st
    th = np.fromfile(SNAP_BIN, dtype="<u2")[:cw * ch].astype(np.float32).reshape(ch, cw)
    sx, sy, sz, ox, oy = snap["sx"], snap["sy"], snap["sz"], snap["ox"], snap["oy"]; wz = snap["waterZ"]
else:
    # The v71 snapshot files are gone after the mod folder moved to v72; build a synthetic
    # plain with a winding pre-existing thin-river ditch so the prototype can still run.
    print("snapshot missing -> using synthetic terrain (marked in the output)")
    st = 1; sx, sy, sz, ox, oy = 1.0, 1.0, 0.2, 0.0, 0.0
    cw, ch = 900, 700; wz = 10.1167
    yy, xx = np.mgrid[0:ch, 0:cw].astype(np.float32)
    th = ((12.0 + 0.25 * np.sin(xx / 55.0) + 0.15 * np.cos(yy / 41.0)) / 0.2).astype(np.float32)
    # old thin-river ditch along y = 350 + 60*sin(x/120): half width 9, depth 0.9
    cy = 350.0 + 60.0 * np.sin(xx[0] / 120.0)
    ditch = np.abs(yy - cy[None, :]) < 9.0
    th = np.where(ditch, th - 0.9 / 0.2, th)
    snap = {"paths": [{"prio": 0, "pts": [[float(x), float(350.0 + 60.0 * math.sin(x / 120.0)), 1.0, float(12.0 + 0.25 * math.sin(x / 55.0) - 0.05), 1.0, 1.0] for x in range(60, 840, 4)]}]}
bump_world = (0.05 / 3.0) * (65535.0 / 255.0) * sz
FEATHER = 15.0
print("bump_world=%.4f world units, feather=%.1f world units" % (bump_world, FEATHER))

mains = [p for p in snap["paths"] if p["prio"] == 0]
def build(p):
    pts = np.array([[q[0], q[1], q[2], q[3], q[4], q[5]] for q in p["pts"]], np.float64)  # x,y,scale,z,left,right
    return pts
P = [build(p) for p in mains]

def sample_z(x, y):
    if SYNTHETIC:
        r = int(round(y)); c = int(round(x))
        if r < 0 or r >= ch or c < 0 or c >= cw: return wz
        return float(th[r, c]) * sz
    fx = (x + ox) / (sx * st); fy = (y + oy) / (sy * st)
    c = int(round(fx)); r = int(round(fy))
    if r < 0 or r >= ch: return wz
    return float(th[r, c % cw]) * sz

def carve_pixel(px, py):
    old = sample_z(px, py)
    best = None  # (dist, newZ)
    for pts in P:
        n = len(pts)
        for i in range(n - 1):
            ax, ay = pts[i, 0], pts[i, 1]; bx, by = pts[i + 1, 0], pts[i + 1, 1]
            dx = bx - ax; dy = by - ay; dd = dx * dx + dy * dy
            if dd < 1e-9: continue
            t = ((px - ax) * dx + (py - ay) * dy) / dd
            if t < 0.0 or t > 1.0: continue
            cx = ax + dx * t; cy = ay + dy * t
            # quick reject
            if abs(px - cx) > 40 or abs(py - cy) > 40: continue
            L = math.hypot(dx, dy); nx = -dy / L; ny = dx / L
            lat = (px - cx) * nx + (py - cy) * ny
            sc = pts[i, 2] + (pts[i + 1, 2] - pts[i, 2]) * t
            lf = pts[i, 4] + (pts[i + 1, 4] - pts[i, 4]) * t
            rf = pts[i, 5] + (pts[i + 1, 5] - pts[i, 5]) * t
            halfL = 8.0 * sc * lf; halfR = 8.0 * sc * rf
            half = halfL if lat >= 0 else halfR
            ad = abs(lat)
            if ad > half + FEATHER: continue
            target = pts[i, 3] + (pts[i + 1, 3] - pts[i, 3]) * t
            if ad <= half:
                w = 1.0
            else:
                w = 1.0 - (ad - half) / FEATHER
            newz = old * (1 - w) + (target - bump_world) * w
            if best is None or w > best[0]:
                best = (w, newz)
    return old, (best[1] if best else old), (best[0] if best else 0.0)

def render(name, cx, cy, half, N=700):
    scale = N / (2 * half)
    xs = (cx - half) + (np.arange(N, dtype=np.float32) + 0.5) / scale
    ys = (cy - half) + (np.arange(N, dtype=np.float32) + 0.5) / scale
    before = np.zeros((N, N), np.float32); after = np.zeros((N, N), np.float32); wmap = np.zeros((N, N), np.float32)
    for j, y in enumerate(ys):
        for i, x in enumerate(xs):
            o, nz, w = carve_pixel(float(x), float(y))
            before[j, i] = o; after[j, i] = nz; wmap[j, i] = w
    # same colormap for both
    zmin, zmax = 9.0, 13.5
    def col(z):
        t = np.clip((z - zmin) / (zmax - zmin), 0, 1)
        # simple terrain gradient (blue-green -> tan)
        r = 40 + 190 * t; g = 90 + 110 * t; b = 80 + 40 * t
        return np.stack([r, g, b], axis=-1).astype(np.uint8)
    A = Image.fromarray(col(before), "RGB"); B = Image.fromarray(col(after), "RGB")
    out = Image.new("RGB", (N * 2 + 6, N + 24), (20, 24, 28)); out.paste(A, (0, 24)); out.paste(B, (N + 6, 24))
    dr = ImageDraw.Draw(out)
    dr.text((8, 6), ("SYNTHETIC " if SYNTHETIC else "") + "BEFORE terrain  centre (%.0f,%.0f) half %.0f" % (cx, cy, half), fill=(235, 235, 220))
    dr.text((N + 14, 6), "AFTER original-style carve: band=target-%.2f, feather %.0f outside banks" % (bump_world, FEATHER), fill=(235, 235, 220))
    p = os.path.join(outdir, name); out.save(p); print("saved", p, "changed px:", int((wmap > 0).sum()))
    # cross-section at y=cy
    j = N // 2
    print("  cross-section y=%.0f: old z range %.2f..%.2f, new z range %.2f..%.2f" % (cy, before[j].min(), before[j].max(), after[j].min(), after[j].max()))

if SYNTHETIC:
    render("carve_synthetic.png", 450, 350, 300)
else:
    render("carve_1920_388.png", 1920, 388, 150)
    render("carve_2464_110.png", 2464, 110, 150)
