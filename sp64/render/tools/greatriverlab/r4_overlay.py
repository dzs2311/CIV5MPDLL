#!/usr/bin/env python3
"""R4 overlay diagnostic: render one region with pre-carve terrain, river
sections, final water triangles and bank-decal triangles on the same world XY.

Run with the Python that has Pillow (python 3.12 in this workspace).
"""
from __future__ import annotations

import argparse
import json
import math
import struct
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


def font(size: int):
    for name in ("msyh.ttc", "msyhbd.ttc", "arial.ttf"):
        try:
            return ImageFont.truetype("C:/Windows/Fonts/" + name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def hex_points(cx: float, cy: float):
    # Same pointy-top hex as the snapshot report / atlas grid.
    return [(cx, cy - 36.95), (cx + 32, cy - 18.475), (cx + 32, cy + 18.475),
            (cx, cy + 36.95), (cx - 32, cy + 18.475), (cx - 32, cy - 18.475)]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--run-dir", required=True)
    ap.add_argument("--tile", help="tile x,y")
    ap.add_argument("--center", help="world x,y (falls back to tile centre)")
    ap.add_argument("--radius", type=float, default=170.0)
    ap.add_argument("--out", required=True)
    ap.add_argument("--title", default="")
    args = ap.parse_args()

    run = Path(args.run_dir)
    data = json.loads((run / "river-snapshot-latest.json").read_text(encoding="utf-8"))
    w, h = data["mapW"], data["mapH"]
    plots = data["plots"]
    tile = None
    if args.tile:
        tile = tuple(int(v) for v in args.tile.split(","))
    if args.center:
        cx, cy = (float(v) for v in args.center.split(","))
    elif tile:
        found = [p for p in plots if (p[0], p[1]) == tile]
        if not found:
            raise SystemExit("tile %s is not in snapshot plots; pass --center" % (tile,))
        cx, cy = found[0][5], found[0][6]
    else:
        raise SystemExit("--tile or --center is required")

    width, height = 1500, 1050
    span = args.radius * 2.0
    scale = min(width / span, height / span)
    def pos(x, y):
        return (width / 2 + (x - cx) * scale, height / 2 - (y - cy) * scale)

    im = Image.new("RGB", (width, height), "#0c1720")
    draw = ImageDraw.Draw(im, "RGBA")
    # 1) Pre-carve terrain background from the every-2nd-sample snapshot bin.
    raw_bin = (run / "river-snapshot-latest.bin").read_bytes()
    st = data.get("stride", 2)
    cw = data["samplesX"] // st
    ch = data["samplesY"] // st
    sx, sy, ox, oy = data["sx"], data["sy"], data["ox"], data["oy"]
    water_z = data["waterZ"]
    sz = data["sz"]
    for py in range(height):
        wy = cy + (height / 2 - py) / scale
        r = int(round((wy + oy) / sy / st))
        if r < 0 or r >= ch:
            continue
        for px in range(width):
            wx = cx + (px - width / 2) / scale
            c = int(round((wx + ox) / sx / st))
            if c < 0 or c >= cw:
                continue
            v = struct.unpack_from("<H", raw_bin, (r * cw + c) * 2)[0]
            z = v / 255.0 * sz
            if z <= water_z + 0.05:
                col = (30, 75, 105)
            else:
                t = max(0.0, min(1.0, (z - water_z) / 5.0))
                col = (46 + int(65 * t), 62 + int(70 * t), 44 + int(36 * t))
            im.putpixel((px, py), col)
    draw = ImageDraw.Draw(im, "RGBA")
    # 2) Bank decals (world XY reconstructed from the normalised rect).
    dpath = run / "river-decals.json"
    if dpath.exists():
        dec = json.loads(dpath.read_text(encoding="utf-8"))
        palette = [(255, 190, 80), (245, 130, 60), (225, 70, 50), (180, 230, 120),
                   (120, 200, 255), (220, 140, 255), (255, 240, 130)]
        for d in dec.get("decals", []):
            pts = []
            for wx, wy, u, v in d["verts"]:
                pts.append(pos(wx, wy))
            col = palette[d["tex"][0] % len(palette)]
            for i in range(0, len(pts), 3):
                tri = pts[i:i + 3]
                if len(tri) == 3 and not (max(p[0] for p in tri) < 0 or min(p[0] for p in tri) > width or
                                          max(p[1] for p in tri) < 0 or min(p[1] for p in tri) > height):
                    draw.polygon(tri, fill=col + (70,), outline=col + (180,))
    # 3) Final water triangles, classified by river-meta.txt.
    meta = (run / "river-meta.txt").read_text().splitlines()
    base, stock_n, stem_end = (int(v) for v in meta[0].split())
    raw = (run / "river-snapshot-latest.mesh").read_bytes()
    tag, vb, ib = struct.unpack_from("<III", raw)
    verts = list(struct.iter_unpack("<3f20x", raw[12:12 + vb]))
    idx = [i for i, in struct.iter_unpack("<I", raw[12 + vb:])]
    def is_stock(i):
        return base <= i < base + stock_n
    for k in range(0, len(idx), 3):
        tri = idx[k:k + 3]
        xy = [pos(verts[i][0], verts[i][1]) for i in tri]
        if max(p[0] for p in xy) < 0 or min(p[0] for p in xy) > width or \
           max(p[1] for p in xy) < 0 or min(p[1] for p in xy) > height:
            continue
        nstock = sum(1 for i in tri if is_stock(i))
        if nstock == 3:
            fill, line = (35, 155, 200, 85), (70, 225, 255, 255)
        elif nstock:
            fill, line = (235, 190, 70, 95), (255, 230, 120, 255)
        else:
            fill, line = (40, 110, 235, 75), (100, 180, 255, 210)
        draw.polygon(xy, fill=fill, outline=line)
    # 4) Planned centreline sections.
    for path in data.get("paths", []):
        pts = [pos(p[0], p[1]) for p in path["pts"]]
        if len(pts) > 1:
            draw.line(pts, fill=(255, 70, 200, 230), width=2)
    # 5) Hex grid for all river/water plots in view and the target tile.
    for x, y, river, edges, kind, a, b in plots:
        if abs(a - cx) > args.radius + 40 or abs(b - cy) > args.radius + 40:
            continue
        pts = [pos(px, py) for px, py in hex_points(a, b)]
        col = (255, 255, 255, 150 if (x, y) == tile else 80)
        draw.line(pts + [pts[0]], fill=col, width=3 if (x, y) == tile else 1)
        draw.text(pos(a, b + 30), "%d,%d%s" % (x, y, " R" if river else ""), font=font(16),
                  fill=(240, 245, 230, 230))
    if tile:
        a, b = (found[0][5], found[0][6]) if 'found' in locals() and found else (cx, cy)
        pts = [pos(px, py) for px, py in hex_points(a, b)]
        draw.line(pts + [pts[0]], fill=(255, 40, 40, 255), width=4)
    title = args.title or ("tile %s  centre %.1f,%.1f" % (tile, cx, cy))
    draw.rectangle((0, 0, width, 42), fill=(8, 18, 26, 230))
    draw.text((12, 8), title + "  |  water=blue  stock=cyan  seam=yellow  decals=coloured  plan=magenta  grid=hex",
              font=font(18), fill=(235, 240, 245))
    if tile:
        draw.rectangle((0, height - 34, width, height), fill=(8, 18, 26, 230))
        draw.text((12, height - 28), "target tile %d,%d (red hex)" % tile, font=font(18),
                  fill=(255, 210, 210))
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    im.save(out)
    print("wrote", out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
