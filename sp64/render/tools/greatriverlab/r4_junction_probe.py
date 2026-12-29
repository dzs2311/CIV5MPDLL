"""High-resolution probe of a Great River junction: rasterise the final water
mesh against the post-carve ground and report terrain pokes (ground above the
water surface) and water-coverage gaps (carved bed with no water triangle).

Usage: python r4_junction_probe.py --run-dir DIR --center X,Y [--radius 60]
       [--step 0.5] [--out PNG]
"""
import argparse
import json
import math
import struct
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run-dir", required=True)
    ap.add_argument("--center", required=True)
    ap.add_argument("--radius", type=float, default=60.0)
    ap.add_argument("--step", type=float, default=0.5)
    ap.add_argument("--out")
    a = ap.parse_args()
    run = Path(a.run_dir)
    cx, cy = (float(v) for v in a.center.split(","))
    data = json.loads((run / "river-snapshot-latest.json").read_text(encoding="utf-8"))
    sx, sy, ox, oy, sz = data["sx"], data["sy"], data["ox"], data["oy"], data["sz"]
    water_z = data["waterZ"]
    raw = (run / "river-snapshot-latest.mesh").read_bytes()
    tag, vb, ib = struct.unpack_from("<III", raw)
    verts = list(struct.iter_unpack("<3f20x", raw[12:12 + vb]))
    idx = [i for i, in struct.iter_unpack("<I", raw[12 + vb:])]
    W = int(math.ceil(2 * a.radius / a.step)) + 1
    H = W
    xs = cx - a.radius + np.arange(W) * a.step
    ys = cy - a.radius + np.arange(H) * a.step
    gx, gy = np.meshgrid(xs, ys)
    covered = np.zeros((H, W), dtype=bool)
    wz = np.full((H, W), np.nan, dtype=np.float32)
    # triangles whose bbox intersects the window
    tris = []
    for k in range(0, len(idx), 3):
        tri = idx[k:k + 3]
        a0, b0, c0 = (verts[i] for i in tri)
        if max(a0[0], b0[0], c0[0]) < cx - a.radius or min(a0[0], b0[0], c0[0]) > cx + a.radius:
            continue
        if max(a0[1], b0[1], c0[1]) < cy - a.radius or min(a0[1], b0[1], c0[1]) > cy + a.radius:
            continue
        tris.append((a0, b0, c0))
    for a0, b0, c0 in tris:
        det = (b0[0] - a0[0]) * (c0[1] - a0[1]) - (b0[1] - a0[1]) * (c0[0] - a0[0])
        if abs(det) < 1e-9:
            continue
        x0 = max(0, int(math.floor((min(a0[0], b0[0], c0[0]) - xs[0]) / a.step)))
        x1 = min(W - 1, int(math.ceil((max(a0[0], b0[0], c0[0]) - xs[0]) / a.step)))
        y0 = max(0, int(math.floor((min(a0[1], b0[1], c0[1]) - ys[0]) / a.step)))
        y1 = min(H - 1, int(math.ceil((max(a0[1], b0[1], c0[1]) - ys[0]) / a.step)))
        if x1 < x0 or y1 < y0:
            continue
        px = gx[y0:y1 + 1, x0:x1 + 1]
        py = gy[y0:y1 + 1, x0:x1 + 1]
        u = ((px - a0[0]) * (c0[1] - a0[1]) - (py - a0[1]) * (c0[0] - a0[0])) / det
        v = ((b0[0] - a0[0]) * (py - a0[1]) - (b0[1] - a0[1]) * (px - a0[0])) / det
        t = 1 - u - v
        inside = (u >= -1e-5) & (v >= -1e-5) & (t >= -1e-5)
        if not inside.any():
            continue
        z = t * a0[2] + u * b0[2] + v * c0[2]
        sub_c = covered[y0:y1 + 1, x0:x1 + 1]
        sub_z = wz[y0:y1 + 1, x0:x1 + 1]
        upd = inside & (~sub_c | (z > sub_z))
        sub_c[upd] = True
        sub_z[upd] = z[upd]
    # ground bilinear
    ground = np.fromfile(run / "river-terrain-final.bin", dtype="<u2").reshape(data["samplesY"], data["samplesX"]).astype(np.float32) * (sz / 256.0)
    fx = (gx + ox) / sx
    fy = (gy + oy) / sy
    c0 = np.floor(fx).astype(int)
    r0 = np.floor(fy).astype(int)
    tx = fx - c0
    ty = fy - r0
    c0 = np.clip(c0, 0, data["samplesX"] - 2)
    r0 = np.clip(r0, 0, data["samplesY"] - 2)
    gz = ((ground[r0, c0] * (1 - tx) + ground[r0, c0 + 1] * tx) * (1 - ty) +
          (ground[r0 + 1, c0] * (1 - tx) + ground[r0 + 1, c0 + 1] * tx) * ty)
    # material nearest (stride 2)
    mat = np.fromfile(run / "river-terrain-final.mat", dtype=np.uint8).reshape(data["samplesY"] // 2, data["samplesX"] // 2)
    mc = np.clip(np.rint((gx + ox) / sx / 2).astype(int), 0, data["samplesX"] // 2 - 1)
    mr = np.clip(np.rint((gy + oy) / sy / 2).astype(int), 0, data["samplesY"] // 2 - 1)
    mval = mat[mr, mc]
    # nearest water level for uncovered pixels (dilate max wz)
    near = np.where(covered, wz, -1e9).astype(np.float32)
    for _ in range(int(24 / a.step)):
        nb = near.copy()
        nb[1:, :] = np.maximum(nb[1:, :], near[:-1, :])
        nb[:-1, :] = np.maximum(nb[:-1, :], near[1:, :])
        nb[:, 1:] = np.maximum(nb[:, 1:], near[:, :-1])
        nb[:, :-1] = np.maximum(nb[:, :-1], near[:, 1:])
        near = nb
    poke = covered & (gz > wz + 0.02)
    clearance = np.where(covered, wz - gz, np.nan)
    if covered.any():
        cv = clearance[covered]
        qs = np.percentile(cv, [0, 1, 5, 10, 25, 50, 75, 90])
        print("clearance min/p1/p5/p10/p25/p50/p75/p90:",
              " ".join(f"{v:.3f}" for v in qs))
        for th in (0.1, 0.2, 0.3, 0.5, 0.75, 1.0):
            print(f"covered clearance < {th}: {int((cv < th).sum())} px")
        iy, ix = np.unravel_index(np.nanargmin(clearance), clearance.shape)
        print("min clearance at", round(float(xs[ix]), 2), round(float(ys[iy]), 2))
    # uncovered, but ground below the nearby river surface: exposed carved bed
    gap = (~covered) & (near > -1e8) & (gz < near - 0.35)
    dry = (~covered) & (~gap)
    print("window", a.radius, "step", a.step, "triangles", len(tris))
    print("covered %.1f%%" % (100.0 * covered.mean()))
    print("pokes", int(poke.sum()), "min clearance", round(float((wz - gz)[covered].min()), 4) if covered.any() else None)
    if poke.any():
        py, px = np.where(poke)
        print("poke samples", [(round(float(xs[int(x)]), 2), round(float(ys[int(y)]), 2),
                                round(float((wz - gz)[int(y), int(x)]), 3))
                               for y, x in list(zip(py, px))[:12]])
    print("exposed-bed gaps", int(gap.sum()), "dry", int(dry.sum()))
    print("mat37 in window", int((mval == 37).sum()), "mat37 covered", int(((mval == 37) & covered).sum()))
    if a.out:
        # colors
        rgb = np.zeros((H, W, 3), dtype=np.uint8)
        rgb[dry] = (72, 92, 58)
        rgb[covered] = (40, 90, 140)
        rgb[covered & (clearance < 0.2)] = (255, 140, 20)
        rgb[gap] = (240, 190, 40)
        rgb[poke] = (240, 40, 40)
        rgb[(mval == 37) & ~covered] = (220, 60, 220)
        im = Image.fromarray(rgb).resize((900, 900), Image.NEAREST)
        dr = ImageDraw.Draw(im, "RGBA")
        # overlay water triangle edges
        sc = 900.0 / (2 * a.radius)
        def pos(x, y):
            return ((x - (cx - a.radius)) * sc, (y - (cy - a.radius)) * sc)
        for a0, b0, c0v in tris:
            dr.line([pos(a0[0], a0[1]), pos(b0[0], b0[1]), pos(c0v[0], c0v[1]), pos(a0[0], a0[1])],
                    fill=(255, 255, 255, 90), width=1)
        # hex grid of great tiles
        HEX = [(0, -36.95), (32, -18.475), (32, 18.475), (0, 36.95), (-32, 18.475), (-32, -18.475)]
        for p in data["plots"]:
            if p[2] != 1:
                continue
            pts = [pos(p[5] + hx, p[6] + hy) for hx, hy in HEX]
            dr.line(pts + [pts[0]], fill=(200, 200, 200, 120), width=1)
        dr.text((8, 6), f"junction {cx:.1f},{cy:.1f} blue=water red=poke yellow=exposed-bed magenta=mat37",
                fill=(255, 255, 255, 255), font=ImageFont.load_default())
        im.save(a.out)
        print("wrote", a.out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
