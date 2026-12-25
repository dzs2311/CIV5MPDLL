# AFTER-fix offline check: apply the same restore as runtime CarveChannel to the
# snapshot terrain, then clamp kept stock vertices above the restored ground and
# clamp their uv1.x to the opaque 0.5 (bridge already opaque), then render with
# river_alpha_new opacity.  Uses welded_tris.json produced by repro_welded.py.
import json, os, math, collections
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
mains = [np.array([[q[0], q[1]] for q in p["pts"]], np.float64) for p in snap["paths"] if p["prio"] == 0]
def dist_to_main(px, py, M):
    best = 1e18
    for k in range(len(M) - 1):
        a = M[k]; b = M[k + 1]; dx = b[0] - a[0]; dy = b[1] - a[1]; dd = dx * dx + dy * dy
        t = 0.0 if dd < 1e-12 else max(0.0, min(1.0, ((px - a[0]) * dx + (py - a[1]) * dy) / dd))
        ex = a[0] + t * dx - px; ey = a[1] + t * dy - py; d2 = ex * ex + ey * ey
        if d2 < best: best = d2
    return math.sqrt(best)
# ---- terrain restore (same as runtime) ----
tiles = set()
for ty in range(0, SY // 64):
    for tx in range(0, SX // 64):
        hx = tx - (ty >> 1); wx = hx * 64 + ty * 32 + 32 - ox; wy = ((ty * 64 + 128) * sy) - oy
        for M in mains:
            if np.min(np.hypot(M[:, 0] - wx, M[:, 1] - wy)) < 38.0: tiles.add((tx, ty)); break
restored = 0
for tx, ty in sorted(tiles):
    hx = tx - (ty >> 1); tcx = hx * 64 + ty * 32 + 32 - ox; tcy = ((ty * 64 + 128) * sy) - oy
    R = 38.0
    tc0 = max(0, int(math.floor((tcx - R + ox) / (sx * st)))); tc1 = min(cw - 1, int(math.ceil((tcx + R + ox) / (sx * st))))
    tr0 = max(0, int(math.floor((tcy - R + oy) / (sy * st)))); tr1 = min(ch - 1, int(math.ceil((tcy + R + oy) / (sy * st))))
    M = min(mains, key=lambda m: np.min(np.hypot(m[:, 0] - tcx, m[:, 1] - tcy)))
    hist = collections.Counter(); cells = []
    for r in range(tr0, tr1 + 1):
        py = (r * st) * sy - oy
        for c in range(tc0, tc1 + 1):
            px = (c * st) * sx - ox
            ddx = (px - tcx) / 34.0; ddy = (py - tcy) / 34.0; ax = abs(ddx); ay = abs(ddy)
            if ax > 0.75 or ay > 0.75 or ax + ay * 0.577 > 0.85: continue
            hb = int(th[r, c]) >> 8
            if hb * 0.2 < wz + 0.3: continue
            hist[hb] += 1; cells.append((r, c, px, py, hb))
    if len(cells) < 80: continue
    nb = hist.most_common(1)[0][0]
    for r, c, px, py, hb in cells:
        if hb < nb and 10.5 < dist_to_main(px, py, M) <= 72.0:
            th[r, c] = float(nb << 8); restored += 1
print("restored samples:", restored)
def gz(x, y):
    c = int(round((x + ox) / (sx * st))) % cw; r = max(0, min(ch - 1, int(round((y + oy) / (sy * st)))))
    return float(th[r, c]) / 255.0 * sz
# ---- clamp kept stock vertices (z above restored ground, uv1.x >= 0.5) ----
fixed = 0
for tv, kind in tris:
    if kind != "stock": continue
    for v in tv:
        g = gz(v[0], v[1]) + 0.12
        if v[2] < g: v[2] = g; fixed += 1
        if v[3] < 0.5: v[3] = 0.5
print("stock vertices raised above restored ground:", fixed)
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
    alpha_map = np.zeros((N, N), np.float32); z_map = np.full((N, N), -1e9, np.float32)
    for tv, kind in tris:
        P = [((v[0] - (cx - half)) * scale, (v[1] - (cy - half)) * scale) for v in tv]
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
        zz = w0 * tv[0][2] + w1 * tv[1][2] + w2 * tv[2][2]
        a = sample_alpha(u, v)
        sub = alpha_map[y0:y1 + 1, x0:x1 + 1]; zsub = z_map[y0:y1 + 1, x0:x1 + 1]
        upd = inside & (zz > zsub)
        sub[upd] = a[upd]; zsub[upd] = zz[upd]
    op = np.clip(alpha_map * 1.25, 0, 1)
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
    out.convert("RGB").save(os.path.join(outdir, name)); print("saved", name, "mean opacity %.2f" % float(op.mean()))
render("after_t93_47.png", 1920, 388, 110, 1000, True, "AFTER fix: restored terrain + stock z clamp + uv1 clamp to 0.5 (opaque); same river mesh topology")
render("after_t102_42.png", 2464, 120, 130, 1000, True, "AFTER fix: tile 102,42 area")
render("after_full.png", 0, 0, 2400, 1800, False, "AFTER fix: whole map (restored terrain, opaque kept stock strips)")
