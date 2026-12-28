#!/usr/bin/env python3
"""R4.1 numeric checks: compare the frozen plan, final water mesh, post-carve
ground and decal triangles in one run directory.

Usage: python r4_verify.py --run-dir <mode dir> [--out report.json]
"""
from __future__ import annotations

import argparse
import json
import math
import struct
from collections import defaultdict
from pathlib import Path


def read_bin(path: Path, w: int, h: int):
    return list(struct.unpack("<%dH" % (w * h), path.read_bytes()))


def tri_contains(px, py, a, b, c):
    d1 = (px - b[0]) * (a[1] - b[1]) - (a[0] - b[0]) * (py - b[1])
    d2 = (px - c[0]) * (b[1] - c[1]) - (b[0] - c[0]) * (py - c[1])
    d3 = (px - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (py - a[1])
    neg = d1 < 0 or d2 < 0 or d3 < 0
    pos = d1 > 0 or d2 > 0 or d3 > 0
    return not (neg and pos)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--run-dir", required=True)
    ap.add_argument("--out")
    args = ap.parse_args()
    run = Path(args.run_dir)
    data = json.loads((run / "river-snapshot-latest.json").read_text(encoding="utf-8"))
    base, stock_n, stem_end = (int(v) for v in (run / "river-meta.txt").read_text().splitlines()[0].split())
    raw = (run / "river-snapshot-latest.mesh").read_bytes()
    tag, vb, ib = struct.unpack_from("<III", raw)
    verts = list(struct.iter_unpack("<3f20x", raw[12:12 + vb]))
    idx = [i for i, in struct.iter_unpack("<I", raw[12 + vb:])]
    report = {"mesh": {"vertices": len(verts), "indices": len(idx), "triangles": len(idx) // 3}}
    report["mesh"]["stock_vertices"] = stock_n
    report["mesh"]["generated_base"] = base
    report["mesh"]["stem_end"] = stem_end
    # triangle stats
    neg = 0
    max_area = 0.0
    nonfinite = 0
    for k in range(0, len(idx), 3):
        tri = idx[k:k + 3]
        a, b, c = (verts[i] for i in tri)
        if not all(math.isfinite(v) for p in (a, b, c) for v in p):
            nonfinite += 1
            continue
        area = 0.5 * ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
        if area < 0:
            neg += 1
        max_area = max(max_area, abs(area))
    report["mesh"].update({"negative_area": neg, "max_area": round(max_area, 3),
                           "nonfinite": nonfinite})
    # plan points and sections (extra fields x,y,scale,z,lf,rf,nx,ny,lh,rh)
    plan_pts = []
    bank_xy = []
    for p in data["paths"]:
        for q in p["pts"]:
            plan_pts.append((q[0], q[1], q[3]))
            nx, ny, lh, rh = q[6], q[7], q[8], q[9]
            bank_xy.append((q[0] + nx * lh, q[1] + ny * lh))
            bank_xy.append((q[0] - nx * rh, q[1] - ny * rh))
    report["plan"] = {"paths": len(data["paths"]),
                      "sections": sum(len(p["pts"]) for p in data["paths"])}
    # spatial grid helper
    def make_grid(points, cell):
        g = defaultdict(list)
        for it in points:
            g[(int(math.floor(it[0] / cell)), int(math.floor(it[1] / cell)))].append(it)
        return g, cell
    def nearest(grid, cell, x, y):
        gx, gy = int(math.floor(x / cell)), int(math.floor(y / cell))
        best = None
        best_d2 = 1e30
        for r in range(0, 8):
            for dx in range(-r, r + 1):
                for dy in range(-r, r + 1):
                    if max(abs(dx), abs(dy)) != r:
                        continue
                    for it in grid.get((gx + dx, gy + dy), ()):
                        d2 = (it[0] - x) ** 2 + (it[1] - y) ** 2
                        if d2 < best_d2:
                            best_d2 = d2
                            best = it
            if best is not None and best_d2 <= (r * cell) ** 2:
                return best, math.sqrt(best_d2)
        return best, math.sqrt(best_d2)
    plan_grid, pgc = make_grid(plan_pts, 16.0)
    used = set(idx)
    # shared XY: plan bank endpoints against final mesh vertices
    mesh_grid, mgc = make_grid([(v[0], v[1], v[2]) for v in verts], 16.0)
    dists = []
    for x, y in bank_xy:
        _, d = nearest(mesh_grid, mgc, x, y)
        dists.append(d)
    dists.sort()
    if dists:
        report["shared_xy"] = {
            "count": len(dists),
            "median": round(dists[len(dists) // 2], 4),
            "p95": round(dists[int(len(dists) * 0.95)], 4),
            "max": round(dists[-1], 4),
            "over_2_units": sum(1 for d in dists if d > 2.0),
        }
    # water level: generated mesh vertices against nearest plan section surfaceZ
    def is_stock(i):
        return base <= i < base + stock_n
    dzs = []
    for i in used:
        if is_stock(i):
            continue
        v = verts[i]
        p, d = nearest(plan_grid, pgc, v[0], v[1])
        if p is not None and d <= 1.0:
            dzs.append(abs(v[2] - p[2]))
    dzs.sort()
    report["water_level"] = {
        "compared_generated_vertices": len(dzs),
        "median_dz": round(dzs[len(dzs) // 2], 5) if dzs else None,
        "max_dz": round(dzs[-1], 5) if dzs else None,
        "over_0_02": sum(1 for d in dzs if d > 0.02),
        "over_0_05": sum(1 for d in dzs if d > 0.05),
    }
    # terrain poke check (post-carve ground from lab)
    final_bin = run / "river-terrain-final.bin"
    if final_bin.exists():
        st = 1
        cw = data["samplesX"]
        ch = data["samplesY"]
        ground = read_bin(final_bin, cw, ch)
        sx, sy, ox, oy, sz = data["sx"], data["sy"], data["ox"], data["oy"], data["sz"]
        def ground_z(x, y):
            c = int(round((x + ox) / sx / st))
            r = int(round((y + oy) / sy / st))
            if c < 0 or c >= cw or r < 0 or r >= ch:
                return None
            return ground[r * cw + c] / 255.0 * sz
        poke_gen = 0
        poke_mixed = 0
        min_clearance = 1e9
        pokes = []
        # Sample triangle interiors, not only bank-edge vertices: every ribbon
        # vertex sits on the alpha-faded bank edge where a slightly higher
        # ground is expected. A poke is meaningful when the centre of a water
        # triangle is below the carved ground.
        for k in range(0, len(idx), 3):
            tri = idx[k:k + 3]
            nstock = sum(1 for i in tri if is_stock(i))
            if nstock == 3:
                continue
            a, b, c = (verts[i] for i in tri)
            mx, my, mz = (a[0] + b[0] + c[0]) / 3.0, (a[1] + b[1] + c[1]) / 3.0, (a[2] + b[2] + c[2]) / 3.0
            gz = ground_z(mx, my)
            if gz is None:
                continue
            clearance = mz - gz
            if clearance < min_clearance:
                min_clearance = clearance
            if clearance < -0.02:
                if nstock:
                    poke_mixed += 1
                else:
                    poke_gen += 1
                pokes.append({
                    "triangle": k // 3,
                    "centroid": [round(mx, 2), round(my, 2)],
                    "water_z": round(mz, 3),
                    "ground_z": round(gz, 3),
                    "clearance": round(clearance, 3),
                    "stock_vertices": nstock,
                    "verts": [[round(v[0], 2), round(v[1], 2), round(v[2], 3)] for v in (a, b, c)],
                })
        report["ground"] = {"generated_centroid_pokes": poke_gen,
                            "mixed_seam_centroid_pokes": poke_mixed,
                            "min_clearance": round(min_clearance, 4),
                            "pokes": sorted(pokes, key=lambda p: p["clearance"])[:40]}
    # decal check: triangles whose centroid is inside final water and/or very
    # close to any centreline (would be an internal transverse strip).
    dpath = run / "river-decals.json"
    if dpath.exists():
        dec = json.loads(dpath.read_text(encoding="utf-8"))
        # spatial index of water triangles by bbox cell
        cgrid = defaultdict(list)
        cell = 24.0
        for k in range(0, len(idx), 3):
            tri = idx[k:k + 3]
            a, b, c = (verts[i] for i in tri)
            x0, x1 = min(a[0], b[0], c[0]), max(a[0], b[0], c[0])
            y0, y1 = min(a[1], b[1], c[1]), max(a[1], b[1], c[1])
            for gx in range(int(math.floor(x0 / cell)), int(math.floor(x1 / cell)) + 1):
                for gy in range(int(math.floor(y0 / cell)), int(math.floor(y1 / cell)) + 1):
                    cgrid[(gx, gy)].append((a, b, c))
        def inside_water(x, y):
            for a, b, c in cgrid.get((int(math.floor(x / cell)), int(math.floor(y / cell))), ()):
                if tri_contains(x, y, a, b, c):
                    return True
            return False
        ntri = 0
        inside = 0
        near_centre = 0
        near_centre_inside = 0
        for d in dec.get("decals", []):
            vs = d["verts"]
            for i in range(0, len(vs) - 2, 3):
                ntri += 1
                cx = (vs[i][0] + vs[i + 1][0] + vs[i + 2][0]) / 3.0
                cy = (vs[i][1] + vs[i + 1][1] + vs[i + 2][1]) / 3.0
                inw = inside_water(cx, cy)
                if inw:
                    inside += 1
                p, dist = nearest(plan_grid, pgc, cx, cy)
                if dist < 2.5:
                    near_centre += 1
                    if inw:
                        near_centre_inside += 1
        report["decals"] = {"triangles": ntri, "centroid_inside_water": inside,
                            "centroid_near_centreline_2_5": near_centre,
                            "near_centre_and_inside_water": near_centre_inside}
    text = json.dumps(report, ensure_ascii=False, indent=2)
    print(text)
    if args.out:
        Path(args.out).parent.mkdir(parents=True, exist_ok=True)
        Path(args.out).write_text(text + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
