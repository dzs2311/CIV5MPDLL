# Alpha-aware offline render of the reproduced welded mesh over the real snapshot terrain.
# Water opacity = river_alpha_new.dds sampled at the interpolated uv1 (u1.x along, v1.y across).
import json, os, math
import numpy as np
from PIL import Image, ImageDraw
mod = r"E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 71)\DLL\SP64"
outdir = os.path.join(os.environ.get("TEMP", "."), "gr_repro")
snap = json.load(open(os.path.join(mod, "river-snapshot-latest.json")))
st = int(snap["stride"]); SX, SY = int(snap["samplesX"]), int(snap["samplesY"]); cw = (SX + st - 1) // st; ch = (SY + st - 1) // st
th = np.fromfile(os.path.join(mod, "river-snapshot-latest.bin"), dtype="<u2")[:cw * ch].astype(np.float32).reshape(ch, cw)
sx, sy, sz, ox, oy = snap["sx"], snap["sy"], snap["sz"], snap["ox"], snap["oy"]; wz = snap["waterZ"]
alpha_tex = np.asarray(Image.open(r"F:\c5-64bit-work\decal_extract\river_alpha_new.dds").convert("RGBA"))[:, :, 3].astype(np.float32) / 255.0
A_H, A_W = alpha_tex.shape
tris = json.load(open(os.path.join(outdir, "welded_tris.json")))
def sample_alpha(u, v):
    c = np.clip(np.round(u * (A_W - 1)).astype(np.int32), 0, A_W - 1); r = np.clip(np.round(v * (A_H - 1)).astype(np.int32), 0, A_H - 1)
    return alpha_tex[r, c]
def render(name, cx, cy, half, N=1000, wire=False, title=""):
    scale = N / (2 * half)
    xs_ = (cx - half) + (np.arange(N, dtype=np.float32) + 0.5) / scale
    ys_ = (cy - half) + (np.arange(N, dtype=np.float32) + 0.5) / scale
    fx = (xs_ + ox) / (sx * st); fy = (ys_ + oy) / (sy * st)
    c0 = np.clip(np.floor(fx).astype(np.int32), 0, cw - 2); r0 = np.clip(np.floor(fy).astype(np.int32), 0, ch - 2)
    fc = (fx - np.floor(fx))[None, :]; fr = (fy - np.floor(fy))[:, None]
    h00 = th[r0][:, c0]; h10 = th[r0][:, c0 + 1]; h01 = th[r0 + 1][:, c0]; h11 = th[r0 + 1][:, c0 + 1]
    z = ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) / 255.0 * sz
    dzdx = np.gradient(z, axis=1) * scale; dzdy = np.gradient(z, axis=0) * scale
    shade = np.clip(0.95 - 2.6 * (dzdx * 0.55 + dzdy * 0.45), 0.55, 1.35)
    zs = np.array([wz - 0.9, wz + 0.35, wz + 0.75, wz + 1.1, wz + 1.7, wz + 3.5, wz + 9.0], np.float32)
    cols_ = np.array([[30, 62, 74], [46, 80, 84], [92, 94, 78], [150, 130, 96], [196, 180, 136], [136, 150, 96], [140, 156, 100]], np.float32)
    rgb = np.stack([np.interp(z, zs, cols_[:, k]) for k in range(3)], axis=-1)
    bg = np.clip(rgb * shade[..., None], 0, 255).astype(np.float32)
    water = np.array([70.0, 130.0, 200.0], np.float32)
    alpha_map = np.zeros((N, N), np.float32); kind_map = np.zeros((N, N), np.uint8)
    # rasterize triangles in view
    for tv, kind in tris:
        P = [( (v[0] - (cx - half)) * scale, (v[1] - (cy - half)) * scale ) for v in tv]
        x0 = max(0, int(math.floor(min(p[0] for p in P)))); x1 = min(N - 1, int(math.ceil(max(p[0] for p in P))))
        y0 = max(0, int(math.floor(min(p[1] for p in P)))); y1 = min(N - 1, int(math.ceil(max(p[1] for p in P))))
        if x1 < x0 or y1 < y0: continue
        ax, ay = P[0]; bx, by = P[1]; cxp, cyp = P[2]
        den = (by - cyp) * (ax - cxp) + (cxp - bx) * (ay - cyp)
        if abs(den) < 1e-9: continue
        gx = np.arange(x0, x1 + 1) + 0.5; gy = np.arange(y0, y1 + 1) + 0.5
        GX, GY = np.meshgrid(gx, gy)
        w0 = ((by - cyp) * (GX - cxp) + (cxp - bx) * (GY - cyp)) / den
        w1 = ((cyp - ay) * (GX - cxp) + (ax - cxp) * (GY - cyp)) / den
        w2 = 1.0 - w0 - w1
        inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
        if not inside.any(): continue
        u = w0 * tv[0][3] + w1 * tv[1][3] + w2 * tv[2][3]
        v = w0 * tv[0][4] + w1 * tv[1][4] + w2 * tv[2][4]
        a = sample_alpha(u, v)
        sub = alpha_map[y0:y1 + 1, x0:x1 + 1]; kk = kind_map[y0:y1 + 1, x0:x1 + 1]
        upd = inside & (a > sub)
        sub[upd] = a[upd]; kk[upd] = {"main": 1, "bridge": 2, "stock": 3}[kind]
    op = np.clip(alpha_map * 1.25, 0, 1)   # shader alpha approx
    img = bg * (1 - op[..., None]) + water[None, None, :] * op[..., None]
    out = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGB").convert("RGBA")
    if wire:
        dr = ImageDraw.Draw(out, "RGBA")
        for tv, kind in tris:
            p = [((v[0] - (cx - half)) * scale, (v[1] - (cy - half)) * scale) for v in tv]
            if max(q[0] for q in p) < 0 or min(q[0] for q in p) > N or max(q[1] for q in p) < 0 or min(q[1] for q in p) > N: continue
            dr.line([p[0], p[1], p[2], p[0]], fill=(20, 30, 50, 90), width=1)
    dr = ImageDraw.Draw(out); dr.rectangle([0, 0, N, 22], fill=(18, 22, 26, 230))
    dr.text((8, 4), title or name, fill=(235, 235, 220))
    out.convert("RGB").save(os.path.join(outdir, name)); print("saved", name, "mean opacity in view %.2f" % float(op.mean()))
render("before_t93_47.png", 1920, 388, 110, 1000, True, "BEFORE fix (runtime 23:52 mesh reproduced offline): water opacity from river_alpha_new; translucent = green/grey, opaque = blue")
render("before_t102_42.png", 2464, 120, 130, 1000, True, "BEFORE fix: tile 102,42 area")
render("before_t22_53.png", -2640, 760, 130, 1000, True, "BEFORE fix: tile 22,53 area")
render("before_t15_55.png", -3040, 850, 130, 1000, True, "BEFORE fix: tile 15,55 area")
render("before_full.png", 0, 0, 2400, 1800, False, "BEFORE fix: whole map, water opacity from river_alpha_new (green/grey = translucent fade-in)")
