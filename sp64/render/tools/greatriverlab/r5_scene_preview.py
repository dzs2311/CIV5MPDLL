#!/usr/bin/env python3
"""R5 stage-0 offline scene preview.

Read-only. Draws the current final river mesh, centerlines, shoreline,
terrain, water alpha, bank decals, decorative decals and ship anchors for a
replay directory. It never changes the game or a snapshot.

Usage:
  python r5_scene_preview.py --run-dir DIR --out-dir DIR [--case 87_55 ...]
"""
from __future__ import annotations

import argparse
import json
import math
import struct
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

# Pointy-top Civ5 hex, world units (flat-to-flat 64).
HEX = [(0.0, -36.95), (32.0, -18.475), (32.0, 18.475),
       (0.0, 36.95), (-32.0, 18.475), (-32.0, -18.475)]
CASES = [
    ("87_55", 87, 55, "desert ship / bank"),
    ("87_51", 87, 51, "grass confluence"),
    ("91_33", 91, 33, "coastal mouth"),
    ("92_38", 92, 38, "ordinary thin river (not Great River)"),
]
COL = {
    "gen": (42, 120, 205),
    "mixed": (238, 202, 70),
    "stock": (40, 185, 205),
    "hex": (135, 145, 150),
    "center": (255, 60, 220),
    "connector": (255, 155, 40),
    "shore": (245, 248, 250),
    "bad": (255, 40, 40),
    "decor": (255, 170, 60),
}


def font(size=16):
    for name in ("msyh.ttc", "arial.ttf", "segoeui.ttf"):
        try:
            return ImageFont.truetype("C:/Windows/Fonts/" + name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def read_json(p):
    return json.loads(Path(p).read_text(encoding="utf-8"))


def load_run(run):
    run = Path(run)
    snap = read_json(run / "river-snapshot-latest.json")
    meta = (run / "river-meta.txt").read_text().splitlines()[0].split()
    base, stock_n, stem = (int(v) for v in meta[:3])
    raw = (run / "river-snapshot-latest.mesh").read_bytes()
    tag, vb, ib = struct.unpack_from("<III", raw)
    verts = [struct.unpack_from("<8f", raw, 12 + 32 * i) for i in range(vb // 32)]
    idx = list(struct.unpack_from("<%dI" % (ib // 4), raw, 12 + vb))
    tris = []
    for k in range(0, len(idx), 3):
        a, b, c = idx[k:k + 3]
        if max(a, b, c) >= len(verts):
            continue
        nstock = sum(1 for i in (a, b, c) if base <= i < base + stock_n)
        kind = "stock" if nstock == 3 else ("mixed" if nstock else "gen")
        pts = (verts[a], verts[b], verts[c])
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        tris.append({"idx": (a, b, c), "kind": kind, "pts": pts,
                     "bbox": (min(xs), min(ys), max(xs), max(ys))})
    dec = read_json(run / "river-decals.json") if (run / "river-decals.json").exists() else {"textures": [], "decals": []}
    return snap, (base, stock_n, stem), verts, idx, tris, dec


def tri_grid(tris, cell=64.0):
    grid = defaultdict(list)
    for ti, t in enumerate(tris):
        x0, y0, x1, y1 = t["bbox"]
        for gx in range(int(math.floor(x0 / cell)), int(math.floor(x1 / cell)) + 1):
            for gy in range(int(math.floor(y0 / cell)), int(math.floor(y1 / cell)) + 1):
                grid[(gx, gy)].append(ti)
    return grid


def tris_in_box(tris, grid, x0, y0, x1, y1, cell=64.0):
    out = set()
    for gx in range(int(math.floor(x0 / cell)), int(math.floor(x1 / cell)) + 1):
        for gy in range(int(math.floor(y0 / cell)), int(math.floor(y1 / cell)) + 1):
            for ti in grid.get((gx, gy), ()):
                bx0, by0, bx1, by1 = tris[ti]["bbox"]
                if bx1 >= x0 and bx0 <= x1 and by1 >= y0 and by0 <= y1:
                    out.add(ti)
    return [tris[i] for i in out]


def in_tri(x, y, pts):
    a, b, c = pts
    det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    if abs(det) < 1e-9:
        return False
    u = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / det
    v = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / det
    return u >= -1e-5 and v >= -1e-5 and u + v <= 1 + 1e-5


def in_hex(x, y, cx, cy, world_w=0.0):
    dx = x - cx
    if world_w:
        dx -= world_w * round(dx / world_w)
    dy = y - cy
    for i in range(6):
        ax, ay = HEX[i]
        bx, by = HEX[(i + 1) % 6]
        if (bx - ax) * (dy - ay) - (by - ay) * (dx - ax) < 0:
            return False
    return True


def plot_center(snap, tx, ty):
    for p in snap["plots"]:
        if p[0] == tx and p[1] == ty:
            return p[5], p[6]
    sx, sy, ox, oy = snap["sx"], snap["sy"], snap["ox"], snap["oy"]
    # world centre for a plot, accounting for the two margin rows of the grid
    return (64.0 * tx + 32.0 + 32.0 * (ty & 1) - ox,
            (ty + 2) * 64.0 * sy - oy)


def nearest_edge_dist(x, y, pts):
    best = 1e30
    for i in range(3):
        ax, ay = pts[i][0], pts[i][1]
        bx, by = pts[(i + 1) % 3][0], pts[(i + 1) % 3][1]
        dx, dy = bx - ax, by - ay
        ee = dx * dx + dy * dy
        t = 0.0 if ee < 1e-12 else max(0.0, min(1.0, ((x - ax) * dx + (y - ay) * dy) / ee))
        px, py = ax + t * dx, ay + t * dy
        best = min(best, (x - px) ** 2 + (y - py) ** 2)
    return math.sqrt(best)


def boundary_edges(tris):
    edges = defaultdict(list)
    for ti, t in enumerate(tris):
        p = t["pts"]
        for i in range(3):
            a, b = p[i], p[(i + 1) % 3]
            ka = (round(a[0], 3), round(a[1], 3))
            kb = (round(b[0], 3), round(b[1], 3))
            if ka == kb:
                continue
            edges[tuple(sorted((ka, kb)))].append((ti, a, b))
    return [(v[0][0], v[0][1], v[0][2]) for v in edges.values() if len(v) == 1]


def tile_metrics(snap, tris, grid, tx, ty, step=1.0):
    cx, cy = plot_center(snap, tx, ty)
    ww = float(snap.get("worldWidth", 0.0))
    # raster the hex at 1 world-unit spacing
    xs = np.arange(cx - 38, cx + 38 + 1e-6, step, dtype=np.float32)
    ys = np.arange(cy - 38, cy + 38 + 1e-6, step, dtype=np.float32)
    gx, gy = np.meshgrid(xs, ys)
    hexmask = np.array([[in_hex(float(x), float(y), cx, cy, ww) for x in xs] for y in ys])
    main = np.zeros_like(hexmask, dtype=bool)
    stock = np.zeros_like(hexmask, dtype=bool)
    local = tris_in_box(tris, grid, cx - 40, cy - 40, cx + 40, cy + 40)
    for t in local:
        if t["kind"] == "stock":
            dst = stock
        else:
            dst = main
        pts = t["pts"]
        # only test points in the triangle bbox
        j0 = max(0, int(math.floor((min(p[0] for p in pts) - xs[0]) / step)))
        j1 = min(len(xs) - 1, int(math.ceil((max(p[0] for p in pts) - xs[0]) / step)))
        i0 = max(0, int(math.floor((min(p[1] for p in pts) - ys[0]) / step)))
        i1 = min(len(ys) - 1, int(math.ceil((max(p[1] for p in pts) - ys[0]) / step)))
        if j1 < j0 or i1 < i0:
            continue
        subx = gx[i0:i1 + 1, j0:j1 + 1]
        suby = gy[i0:i1 + 1, j0:j1 + 1]
        # vectorized barycentric
        a, b, c = pts
        det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(det) < 1e-9:
            continue
        u = ((subx - a[0]) * (c[1] - a[1]) - (suby - a[1]) * (c[0] - a[0])) / det
        v = ((b[0] - a[0]) * (suby - a[1]) - (b[1] - a[1]) * (subx - a[0])) / det
        inside = (u >= -1e-5) & (v >= -1e-5) & (u + v <= 1 + 1e-5)
        dst[i0:i1 + 1, j0:j1 + 1] |= inside
    hex_area = float(hexmask.sum()) * step * step
    main_area = float((main & hexmask).sum()) * step * step
    stock_area = float((stock & hexmask).sum()) * step * step
    main_cells = [(float(x), float(y)) for x, y, m in zip(gx.ravel(), gy.ravel(), (main & hexmask).ravel()) if m]
    center_dist = None
    if main_cells:
        # nearest main-water sample to the tile centre
        center_dist = min(math.hypot(x - cx, y - cy) for x, y in main_cells)
    # centreline points inside the hex
    centerline_inside = False
    for p in snap.get("paths", []):
        if p.get("prio", 0) != 0:
            continue
        for q in p["pts"]:
            if in_hex(q[0], q[1], cx, cy, ww):
                centerline_inside = True
                break
        if centerline_inside:
            break
    share = main_area / hex_area if hex_area else 0.0
    flags = []
    if main_area <= 0.0:
        flags.append("STOCK_NOT_MAIN" if stock_area > 0 else "NO_WATER")
    if center_dist is not None and center_dist > 20.0 and share < 0.08:
        flags.append("EDGE_ONLY_SUSPECT")
    if not centerline_inside:
        flags.append("CENTERLINE_OUTSIDE")
    return {
        "tile": [tx, ty],
        "center": [round(cx, 2), round(cy, 2)],
        "hex_area": round(hex_area, 1),
        "main_water_area": round(main_area, 1),
        "stock_water_area": round(stock_area, 1),
        "main_water_share": round(share, 4),
        "center_distance": round(center_dist, 2) if center_dist is not None else None,
        "centerline_inside": centerline_inside,
        "flags": flags,
    }


def compute_anchors(snap, tris, grid):
    """Replicate the current BuildShipAnchors point search for stage-0 display."""
    out = {}
    for p in snap["plots"]:
        if not p[2]:
            continue
        tx, ty = p[0], p[1]
        cx, cy = p[5], p[6]
        best = (1e30, None)
        local = tris_in_box(tris, grid, cx - 40, cy - 40, cx + 40, cy + 40)
        for t in local:
            if t["kind"] != "gen":
                continue
            a, b, c = t["pts"]
            edges = [(a, b, c), (b, c, a), (c, a, b)]
            a0, b0, c0 = max(edges, key=lambda e: (e[1][0] - e[0][0]) ** 2 + (e[1][1] - e[0][1]) ** 2)
            length2 = (b0[0] - a0[0]) ** 2 + (b0[1] - a0[1]) ** 2
            area2 = abs((b0[0] - a0[0]) * (c0[1] - a0[1]) - (b0[1] - a0[1]) * (c0[0] - a0[0]))
            if length2 < 1 or length2 > 1600 or area2 < 1e-5:
                continue
            for tt in (0.46, 0.24, 0.68, 0.12, 0.80):
                px = tt * a0[0] + (0.92 - tt) * b0[0] + 0.08 * c0[0]
                py = tt * a0[1] + (0.92 - tt) * b0[1] + 0.08 * c0[1]
                pz = tt * a0[2] + (0.92 - tt) * b0[2] + 0.08 * c0[2]
                x, y = px - cx, py - cy
                if abs(x) > 31.9 or 0.5 * abs(x) + 0.8660254 * abs(y) > 31.9:
                    continue
                score = x * x + y * y + 1500.0 * abs(tt - 0.46)
                if score < best[0]:
                    best = (score, (x, y, pz))
        if best[1] is not None:
            out[(tx, ty)] = best[1]
    return out


def nearest_main_section(snap, x, y):
    """Nearest main-stem section: (distance, yaw, waterWidth, point)."""
    best = None
    for p in snap.get("paths", []):
        if p.get("prio", 0) != 0:
            continue
        pts = p["pts"]
        for k, q in enumerate(pts):
            d = math.hypot(q[0] - x, q[1] - y)
            if best is None or d < best[0]:
                prev = pts[max(0, k - 1)]
                nxt = pts[min(len(pts) - 1, k + 1)]
                tx, ty = nxt[0] - prev[0], nxt[1] - prev[1]
                if abs(tx) + abs(ty) < 1e-9:
                    tx, ty = 1.0, 0.0
                yaw = math.atan2(ty, tx) + math.pi / 2.0
                best = (d, yaw, q[8] + q[9], q)
    return best


def render_ships(snap, tris, grid, center, radius, out, title_text, ship=None):
    """Stage 5A preview: per-tile anchor, river tangent, available width and
    the schematic full-hull footprint. The real ship scale/placement lives in
    the server extra; this panel is a geometry diagnostic."""
    W, H = 1500, 1050
    pos, scale = view_from_center(center, radius)
    cx, cy = center
    im = Image.new("RGBA", (W, H), (18, 24, 26, 255))
    dr = ImageDraw.Draw(im, "RGBA")
    hex_grid(dr, snap, pos, cx, cy, radius)
    local = tris_in_box(tris, grid, cx - radius, cy - radius, cx + radius, cy + radius)
    for t in local:
        if t["kind"] == "stock":
            continue
        dr.polygon([pos(p[0], p[1]) for p in t["pts"]], fill=(48, 118, 150, 120))
    # 5B corridor: the main-stem centreline the moving-ship projection uses.
    for p in snap.get("paths", []):
        if p.get("prio", 0) != 0:
            continue
        pts = [pos(q[0], q[1]) for q in p["pts"]]
        if len(pts) > 1:
            dr.line(pts, fill=(120, 220, 255, 170), width=1)
    anchors = compute_anchors(snap, tris, grid)
    for (tx, ty), (dx, dy, dz) in anchors.items():
        tile = next((p for p in snap["plots"] if p[0] == tx and p[1] == ty), None)
        if tile is None:
            continue
        wx, wy = tile[5] + dx, tile[6] + dy
        sec = nearest_main_section(snap, wx, wy)
        if sec is None:
            continue
        _, yaw, width, _ = sec
        px, py = pos(wx, wy)
        txv, tyv = math.cos(yaw - math.pi / 2.0), math.sin(yaw - math.pi / 2.0)
        # tangent arrow (world tangent is heading; placement yaw = heading + 90 deg)
        ax, ay = pos(wx + txv * 13.0, wy + tyv * 13.0)
        dr.line([(px, py), (ax, ay)], fill=(255, 235, 120, 235), width=2)
        dr.ellipse([px - 4, py - 4, px + 4, py + 4], fill=(255, 235, 120, 255))
        # available width bar across the channel (normal to the tangent)
        nx, ny = -tyv, txv
        x0, y0 = pos(wx - nx * width / 2.0, wy - ny * width / 2.0)
        x1, y1 = pos(wx + nx * width / 2.0, wy + ny * width / 2.0)
        dr.line([(x0, y0), (x1, y1)], fill=(160, 220, 255, 220), width=2)
        if ship and tx == ship[0] and ty == ship[1]:
            length, beam = ship[2], ship[3]
            heading = yaw - math.pi / 2.0
            c, s = math.cos(heading), math.sin(heading)
            hull = [(length / 2.0, 0.0), (length * 0.15, beam / 2.0),
                    (-length / 2.0, beam / 2.0), (-length * 0.42, 0.0),
                    (-length / 2.0, -beam / 2.0), (length * 0.15, -beam / 2.0)]
            pts = [pos(wx + hx * c - hy * s, wy + hx * s + hy * c) for hx, hy in hull]
            dr.polygon(pts, fill=(235, 190, 100, 150), outline=(255, 225, 160, 255))
            dr.text((px + 8, py + 8), f"{ship[5]} L={length:g} B={beam:g}", fill=(255, 240, 200), font=font(13))
    title(dr, title_text + " | yellow dot=anchor, arrow=tangent, blue bar=water width, cyan=corridor centreline, hull=schematic")
    im.convert("RGB").save(out)


def view_from_center(center, radius, W=1500, H=1050):
    cx, cy = center
    scale = min(W / (2 * radius), H / (2 * radius))
    def pos(x, y):
        return (W * 0.5 + (x - cx) * scale, H * 0.5 - (y - cy) * scale)
    return pos, scale


def hex_grid(draw, snap, pos, cx, cy, radius, color=(150, 155, 160, 110)):
    for p in snap["plots"]:
        x, y = p[5], p[6]
        if abs(x - cx) > radius + 80 or abs(y - cy) > radius + 80:
            continue
        pts = [pos(x + hx, y + hy) for hx, hy in HEX]
        draw.line(pts + [pts[0]], fill=color, width=1)


def title(draw, text):
    draw.rectangle([0, 0, 1500, 34], fill=(18, 22, 26, 240))
    draw.text((10, 5), text, fill=(245, 245, 230), font=font(14 if len(text) > 110 else 17))


def render_water(run, snap, tris, grid, center, radius, out, title_text, flags_by_tile):
    W, H = 1500, 1050
    im = Image.new("RGBA", (W, H), (18, 24, 26, 255))
    dr = ImageDraw.Draw(im, "RGBA")
    pos, scale = view_from_center(center, radius)
    cx, cy = center
    hex_grid(dr, snap, pos, cx, cy, radius)
    local = tris_in_box(tris, grid, cx - radius, cy - radius, cx + radius, cy + radius)
    # draw water fills
    for t in local:
        pts = [pos(p[0], p[1]) for p in t["pts"]]
        c = COL[t["kind"]]
        dr.polygon(pts, fill=c + (190,))
    # boundary edges (generated/mixed only)
    for ti, a, b in boundary_edges(tris):
        if tris[ti]["kind"] == "stock":
            continue
        if max(a[0], b[0]) < cx - radius or min(a[0], b[0]) > cx + radius or max(a[1], b[1]) < cy - radius or min(a[1], b[1]) > cy + radius:
            continue
        dr.line([pos(a[0], a[1]), pos(b[0], b[1])], fill=COL["shore"] + (235,), width=2)
    # centerlines
    for p in snap.get("paths", []):
        col = COL["connector"] if p.get("prio", 0) == 2 else COL["center"]
        pts = [pos(q[0], q[1]) for q in p["pts"]]
        if len(pts) > 1:
            dr.line(pts, fill=col + (245,), width=2)
    # labels and flags
    for p in snap["plots"]:
        x, y = p[5], p[6]
        if abs(x - cx) > radius + 40 or abs(y - cy) > radius + 40:
            continue
        if p[2]:
            pts = [pos(x + hx, y + hy) for hx, hy in HEX]
            key = (p[0], p[1])
            if flags_by_tile.get(key):
                dr.line(pts + [pts[0]], fill=COL["bad"] + (255,), width=3)
            else:
                dr.line(pts + [pts[0]], fill=(210, 215, 220, 120), width=1)
            dr.text((pos(x, y)[0] + 3, pos(x, y)[1] - 8), f"{p[0]},{p[1]}", fill=(245, 245, 230), font=font(13))
    title(dr, title_text + " | blue=generated yellow=seam cyan=stock white=shore magenta=center orange=connector red=flagged")
    im.convert("RGB").save(out)


def sample_terrain(snap, path, W, H, center, radius, pos, scale):
    if not Path(path).exists():
        return None
    sx, sy = snap["samplesX"], snap["samplesY"]
    gx, gy = np.meshgrid(np.linspace(0, W - 1, W, dtype=np.float32), np.linspace(0, H - 1, H, dtype=np.float32))
    wx = center[0] + (gx - W * 0.5) / scale
    wy = center[1] - (gy - H * 0.5) / scale
    fx = (wx + snap["ox"]) / snap["sx"]
    fy = (wy + snap["oy"]) / snap["sy"]
    c0 = np.clip(np.floor(fx).astype(np.int32), 0, sx - 2)
    r0 = np.clip(np.floor(fy).astype(np.int32), 0, sy - 2)
    tx = fx - c0
    ty = fy - r0
    arr = np.memmap(path, dtype="<u2", mode="r", shape=(sy, sx)).astype(np.float32) * (snap["sz"] / 256.0)
    z = ((1 - ty) * ((1 - tx) * arr[r0, c0] + tx * arr[r0, c0 + 1]) +
         ty * ((1 - tx) * arr[r0 + 1, c0] + tx * arr[r0 + 1, c0 + 1]))
    return z


def render_terrain(run, snap, center, radius, out, title_text):
    W, H = 1500, 1050
    pos, scale = view_from_center(center, radius)
    paths = {"raw": run / "river-terrain-raw.bin", "final": run / "river-terrain-final.bin",
             "passA": run / "river-terrain-passA.bin", "restored": run / "river-terrain-restored.bin"}
    zf = sample_terrain(snap, paths["final"], W, H, center, radius, pos, scale)
    if zf is None:
        zf = sample_terrain(snap, run / "river-snapshot-latest.post.bin", W, H, center, radius, pos, scale)
    zr = sample_terrain(snap, paths["raw"], W, H, center, radius, pos, scale)
    zp = sample_terrain(snap, paths["passA"], W, H, center, radius, pos, scale)
    if zf is None:
        Image.new("RGB", (W, H), (30, 30, 30)).save(out)
        return
    if zr is None:
        zr = zf
    if zp is None:
        zp = zf
    def gray(z):
        lo, hi = float(np.nanpercentile(z, 2)), float(np.nanpercentile(z, 98))
        v = np.clip((z - lo) / max(hi - lo, 1e-6), 0, 1)
        return np.stack([v, v, v], axis=-1)
    def slope(z):
        gx = np.gradient(z, axis=1) * scale
        gy = np.gradient(z, axis=0) * scale
        v = np.clip(np.sqrt(gx * gx + gy * gy) / 0.7, 0, 1)
        return np.stack([v, 1 - 0.6 * v, 1 - v], axis=-1)
    panels = [("raw height", gray(zr)), ("restored height", gray(zp)), ("final height", gray(zf)), ("final slope", slope(zf))]
    sheet = Image.new("RGB", (W, H), (18, 24, 26))
    for i, (name, rgb) in enumerate(panels):
        im = Image.fromarray((np.clip(rgb, 0, 1) * 255).astype(np.uint8))
        dr = ImageDraw.Draw(im)
        dr.rectangle([0, 0, W, 28], fill=(18, 22, 26))
        dr.text((10, 5), f"{title_text} | {name}", fill=(245, 245, 230), font=font(17))
        im = im.resize((W // 2, H // 2), Image.Resampling.LANCZOS)
        sheet.paste(im, ((i % 2) * (W // 2), (i // 2) * (H // 2)))
    sheet.save(out)


def _lerp_color(v, stops):
    v = max(0.0, min(1.0, float(v)))
    for i in range(len(stops) - 1):
        x0, c0 = stops[i]
        x1, c1 = stops[i + 1]
        if v <= x1:
            t = (v - x0) / max(x1 - x0, 1e-9)
            return tuple(int(c0[k] + (c1[k] - c0[k]) * t) for k in range(3))
    return stops[-1][1]


TERRAIN_STOPS = [(0.0, (25, 42, 72)), (0.18, (36, 78, 76)), (0.38, (66, 108, 60)),
                 (0.58, (128, 128, 72)), (0.78, (184, 156, 98)), (1.0, (238, 224, 190))]
DEPTH_STOPS = [(0.0, (185, 225, 214)), (0.22, (112, 198, 205)), (0.48, (48, 150, 190)),
               (0.72, (28, 88, 148)), (1.0, (10, 24, 68))]


def render_bed_depth(run, snap, tris, grid, center, radius, out, title_text):
    """Ground-height contours + final water depth (waterZ - ground) heatmap."""
    from skimage.measure import find_contours
    W, H = 1500, 1050
    pos, scale = view_from_center(center, radius)
    pw, ph = 700, 900
    px0, py0 = 22, 78
    # world coordinates of the two plot panels
    gx = np.linspace(center[0] - (pw / 2) / scale, center[0] + (pw / 2) / scale, pw)
    gy = np.linspace(center[1] + (ph / 2) / scale, center[1] - (ph / 2) / scale, ph)
    X, Y = np.meshgrid(gx, gy)
    sx, sy = snap["samplesX"], snap["samplesY"]
    fx = (X + snap["ox"]) / snap["sx"]
    fy = (Y + snap["oy"]) / snap["sy"]
    c0 = np.clip(np.floor(fx).astype(np.int32), 0, sx - 2)
    r0 = np.clip(np.floor(fy).astype(np.int32), 0, sy - 2)
    tx = fx - c0
    ty = fy - r0
    fpath = run / "river-terrain-final.bin"
    if not fpath.exists():
        return
    ground = np.memmap(fpath, dtype="<u2", mode="r", shape=(sy, sx)).astype(np.float32) * (snap["sz"] / 256.0)
    z = ((1 - ty) * ((1 - tx) * ground[r0, c0] + tx * ground[r0, c0 + 1]) +
         ty * ((1 - tx) * ground[r0 + 1, c0] + tx * ground[r0 + 1, c0 + 1]))
    # final water z map (top-most triangle) for this view
    wz = np.full((ph, pw), -np.inf, dtype=np.float32)
    for t in tris_in_box(tris, grid, center[0] - radius, center[1] - radius,
                         center[0] + radius, center[1] + radius):
        v = t["pts"]
        sx0 = (min(p[0] for p in v) - center[0]) * scale + pw / 2
        sx1 = (max(p[0] for p in v) - center[0]) * scale + pw / 2
        sy0 = (center[1] - max(p[1] for p in v)) * scale + ph / 2
        sy1 = (center[1] - min(p[1] for p in v)) * scale + ph / 2
        j0 = max(0, int(math.floor(sx0))); j1 = min(pw - 1, int(math.ceil(sx1)))
        i0 = max(0, int(math.floor(sy0))); i1 = min(ph - 1, int(math.ceil(sy1)))
        if j1 < j0 or i1 < i0:
            continue
        yy, xx = np.mgrid[i0:i1 + 1, j0:j1 + 1]
        wx = center[0] + (xx - pw / 2) / scale
        wy = center[1] - (yy - ph / 2) / scale
        a, b, c = v
        det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(det) < 1e-9:
            continue
        u = ((wx - a[0]) * (c[1] - a[1]) - (wy - a[1]) * (c[0] - a[0])) / det
        vv = ((b[0] - a[0]) * (wy - a[1]) - (b[1] - a[1]) * (wx - a[0])) / det
        inside = (u >= -1e-5) & (vv >= -1e-5) & (u + vv <= 1 + 1e-5)
        if inside.any():
            zz = (1 - u - vv) * a[2] + u * b[2] + vv * c[2]
            sub = wz[i0:i1 + 1, j0:j1 + 1]
            sub[inside] = np.maximum(sub[inside], zz[inside])
    covered = np.isfinite(wz)
    depth = np.where(covered, wz - z, 0.0)
    depth = np.clip(depth, 0.0, 2.5)
    # ground color and contours
    lo, hi = float(np.percentile(z, 2)), float(np.percentile(z, 98))
    gv = np.clip((z - lo) / max(hi - lo, 1e-6), 0, 1)
    gimg = np.zeros((ph, pw, 3), dtype=np.uint8)
    for yy in range(ph):
        for xx in range(pw):
            gimg[yy, xx] = _lerp_color(gv[yy, xx], TERRAIN_STOPS)
    # depth color: land muted, water depth ramp
    dimg = np.zeros((ph, pw, 3), dtype=np.uint8)
    for yy in range(ph):
        for xx in range(pw):
            if covered[yy, xx]:
                dimg[yy, xx] = _lerp_color(depth[yy, xx] / 2.5, DEPTH_STOPS)
            else:
                g = int(70 + 60 * gv[yy, xx])
                dimg[yy, xx] = (g, g + 8, g - 6)
    gim = Image.fromarray(gimg); dim = Image.fromarray(dimg)
    gdr = ImageDraw.Draw(gim, "RGBA"); ddr = ImageDraw.Draw(dim, "RGBA")
    # contours: ground every 0.5 world units; depth every 0.25
    step = 0.5
    lev = math.ceil(lo / step) * step
    while lev < hi:
        contours = find_contours(z, lev)
        for cont in contours:
            pts = [(float(p[1]), float(p[0])) for p in cont]
            if len(pts) > 1:
                gdr.line(pts, fill=(250, 245, 220, 180), width=1)
        if contours and int(round(lev / step)) % 2 == 0:
            best = max(contours, key=len)
            pts = [(float(p[1]), float(p[0])) for p in best]
            if len(pts) > 30:
                gdr.text(pts[len(pts) // 2], f"{lev:.1f}", fill=(255, 255, 255, 230), font=font(11))
        lev += step
    dstep = 0.25
    dlev = 0.25
    while dlev < 2.5:
        contours = find_contours(depth, dlev)
        for cont in contours:
            pts = [(float(p[1]), float(p[0])) for p in cont]
            if len(pts) > 1:
                ddr.line(pts, fill=(245, 250, 255, 190), width=1)
        if contours and int(round(dlev / dstep)) % 2 == 0:
            best = max(contours, key=len)
            pts = [(float(p[1]), float(p[0])) for p in best]
            if len(pts) > 40:
                ddr.text(pts[len(pts) // 2], f"{dlev:.2f}", fill=(255, 255, 255, 240), font=font(11))
        dlev += dstep
    sheet = Image.new("RGB", (W, H), (18, 24, 26))
    sheet.paste(gim, (px0, py0)); sheet.paste(dim, (px0 + pw + 30, py0))
    dr = ImageDraw.Draw(sheet)
    dr.rectangle([0, 0, W, 40], fill=(18, 22, 26))
    dr.text((12, 8), title_text + " | left: ground height + 0.5 contours | right: water depth (waterZ - ground), 0.25 contours",
            fill=(245, 245, 230), font=font(16))
    # simple legends
    for i, (name, stops, lo2, hi2) in enumerate([
            ("ground z", TERRAIN_STOPS, lo, hi),
            ("depth", DEPTH_STOPS, 0.0, 2.5)]):
        x = px0 + i * (pw + 30) + 8
        y = py0 + ph + 14
        label = f"{name}: {lo2:.1f} .. {hi2:.1f}"
        if name == "depth" and covered.any():
            label += f" (median {float(np.median(depth[covered])):.2f})"
        dr.text((x, y - 2), label, fill=(230, 230, 220), font=font(13))
        for k in range(40):
            col = _lerp_color(k / 39.0, stops)
            dr.rectangle([x + k * 8, y + 20, x + k * 8 + 7, y + 34], fill=col)
    sheet.save(out)


BANK_STOPS = [(0.0, (70, 58, 40)), (0.25, (148, 128, 88)), (0.5, (245, 245, 235)),
              (0.72, (88, 162, 200)), (1.0, (22, 48, 105))]


def render_bank_distance(snap, tris, grid, center, radius, out, title_text):
    """Signed distance to the final water edge: + inside water, - on land."""
    from scipy.ndimage import distance_transform_edt
    W, H = 1500, 1050
    pw, ph = 1200, 900
    x0, y0 = 150, 78
    dx = 2.0 * radius / pw
    dy = 2.0 * radius / ph
    xs = center[0] - radius + (np.arange(pw, dtype=np.float32) + 0.5) * dx
    ys = center[1] - radius + (np.arange(ph, dtype=np.float32) + 0.5) * dy
    X, Y = np.meshgrid(xs, ys)
    covered = np.zeros((ph, pw), dtype=bool)
    for t in tris_in_box(tris, grid, center[0] - radius, center[1] - radius,
                         center[0] + radius, center[1] + radius):
        v = t["pts"]
        a, b, c = v
        det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(det) < 1e-9:
            continue
        u = ((X - a[0]) * (c[1] - a[1]) - (Y - a[1]) * (c[0] - a[0])) / det
        vv = ((b[0] - a[0]) * (Y - a[1]) - (b[1] - a[1]) * (X - a[0])) / det
        covered |= (u >= -1e-5) & (vv >= -1e-5) & (u + vv <= 1 + 1e-5)
    inside = distance_transform_edt(covered, sampling=(dy, dx)).astype(np.float32)
    outside = distance_transform_edt(~covered, sampling=(dy, dx)).astype(np.float32)
    signed = np.where(covered, inside, -outside)
    # The interesting bank band is near the shoreline; cap the colour range so
    # distant land does not wash out the water/land contrast.
    span = max(8.0, min(20.0, float(np.percentile(np.abs(signed), 98))))
    norm = np.clip((signed + span) / (2.0 * span), 0.0, 1.0)
    img = np.zeros((ph, pw, 3), dtype=np.uint8)
    for yy in range(ph):
        for xx in range(pw):
            img[yy, xx] = _lerp_color(norm[yy, xx], BANK_STOPS)
    im = Image.fromarray(img)
    dr = ImageDraw.Draw(im, "RGBA")
    for level in (-15, -10, -5, 0, 5, 10, 15):
        if abs(level) >= span:
            continue
        contours = find_contours_local(signed, level)
        for cont in contours:
            pts = [(float(p[1]), float(p[0])) for p in cont]
            if len(pts) > 1:
                dr.line(pts, fill=(255, 255, 255, 190 if level == 0 else 120), width=2 if level == 0 else 1)
        if contours:
            best = max(contours, key=len)
            pts = [(float(p[1]), float(p[0])) for p in best]
            if len(pts) > 40:
                dr.text(pts[len(pts) // 2], f"{level:+d}", fill=(255, 255, 255, 235), font=font(11))
    sheet = Image.new("RGB", (W, H), (18, 24, 26))
    sheet.paste(im, (x0, y0))
    d2 = ImageDraw.Draw(sheet)
    d2.rectangle([0, 0, W, 40], fill=(18, 22, 26))
    d2.text((12, 8), title_text + " | signed bank distance: blue=water, brown=land; 0=final shoreline; contours every 5 units",
            fill=(245, 245, 230), font=font(15))
    d2.text((x0, y0 + ph + 12), f"signed distance range: -{span:.1f} .. +{span:.1f} world units (positive inside water, negative on land)",
            fill=(230, 230, 220), font=font(14))
    for k in range(60):
        col = _lerp_color(k / 59.0, BANK_STOPS)
        d2.rectangle([x0 + 420 + k * 9, y0 + ph + 38, x0 + 420 + k * 9 + 8, y0 + ph + 54], fill=col)
    sheet.save(out)


def find_contours_local(field, level):
    from skimage.measure import find_contours
    return find_contours(field, level)


def render_bank_profile(run, snap, tris, grid, center, radius, out, title_text):
    """Across-river cross-section at the strongest bend near the tile centre.

    Shows the final ground line, the final water surface and the wetted depth,
    so the bank slope / inner-outer asymmetry can be read directly.
    """
    sx, sy, sz = snap["samplesX"], snap["samplesY"], snap["sz"]
    ground_arr = np.memmap(run / "river-terrain-final.bin", "<u2", "r", shape=(sy, sx))
    best = None
    for p in snap.get("paths", []):
        if p.get("prio", 0) > 1:
            continue
        pts = p["pts"]
        for k, q in enumerate(pts):
            d = math.hypot(q[0] - center[0], q[1] - center[1])
            if d > radius:
                continue
            lo = max(0, k - 10)
            hi = min(len(pts) - 1, k + 10)
            ax, ay = pts[lo][0], pts[lo][1]
            bx, by = q[0], q[1]
            cx2, cy2 = pts[hi][0], pts[hi][1]
            ux, uy = bx - ax, by - ay
            vx, vy = cx2 - bx, cy2 - by
            lu, lv = math.hypot(ux, uy), math.hypot(vx, vy)
            bend = 0.0
            if lu > 1e-6 and lv > 1e-6:
                bend = max(-1.0, min(1.0, 2.5 * (ux * vy - uy * vx) / (lu * lv)))
            score = abs(bend) * 2.0 - d * 0.02
            if best is None or score > best[0]:
                best = (score, bend, q, pts, k)
    if best is None:
        return
    _, bend, q, pts, k = best
    cx, cy = q[0], q[1]
    nx, ny = q[6], q[7]
    half = max(q[8], q[9], 4.0)
    D = max(22.0, min(48.0, half * 4.0 + 12.0))
    n = 481
    ds = np.linspace(-D, D, n)
    local = tris_in_box(tris, grid, cx - D - 2, cy - D - 2, cx + D + 2, cy + D + 2)
    gz = np.full(n, np.nan)
    wz = np.full(n, np.nan)
    for i, d in enumerate(ds):
        x = cx + nx * d
        y = cy + ny * d
        c = int(round((x + snap["ox"]) / snap["sx"]))
        r = int(round((y + snap["oy"]) / snap["sy"]))
        if snap.get("wrapX"):
            c %= sx
        if 0 <= r < sy and 0 <= c < sx:
            gz[i] = float(ground_arr[r, c]) * sz / 256.0
        for t in local:
            x0, y0, x1, y1 = t["bbox"]
            if x < x0 - 1e-6 or x > x1 + 1e-6 or y < y0 - 1e-6 or y > y1 + 1e-6:
                continue
            if not in_tri(x, y, t["pts"]):
                continue
            a, b, cc = t["pts"]
            det = (b[0] - a[0]) * (cc[1] - a[1]) - (b[1] - a[1]) * (cc[0] - a[0])
            if abs(det) < 1e-9:
                continue
            u = ((x - a[0]) * (cc[1] - a[1]) - (y - a[1]) * (cc[0] - a[0])) / det
            v = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / det
            t0 = 1.0 - u - v
            wz[i] = t0 * a[2] + u * b[2] + v * cc[2]
            break
    covered = np.isfinite(wz)
    valid = ~np.isnan(gz)
    zlo = float(np.nanmin(gz[valid]))
    zhi = float(np.nanmax(gz[valid]))
    if covered.any():
        zlo = min(zlo, float(np.nanmin(wz[covered])))
        zhi = max(zhi, float(np.nanmax(wz[covered])))
    pad = max(0.35, (zhi - zlo) * 0.10)
    zmin, zmax = zlo - pad, zhi + pad
    W, H = 1400, 780
    left, right, top, bottom = 110, 40, 110, 120
    pw, ph = W - left - right, H - top - bottom
    im = Image.new("RGB", (W, H), (16, 22, 26))
    dr = ImageDraw.Draw(im, "RGBA")

    def X(d):
        return left + (d + D) / (2.0 * D) * pw

    def Y(z):
        return top + (zmax - z) / (zmax - zmin) * ph

    dr.text((left, 12), title_text, fill=(235, 240, 240), font=font(20))
    dr.text((left, 44), f"剖面中心 ({cx:.1f}, {cy:.1f})  bend={bend:+.2f}  "
            f"半宽 L/R={q[8]:.1f}/{q[9]:.1f}  + 左岸 / - 右岸", fill=(180, 200, 210), font=font(15))
    zstep = 0.5 if (zmax - zmin) < 4.0 else 1.0
    z = math.floor(zmin / zstep) * zstep
    while z <= zmax:
        y = Y(z)
        dr.line([(left, y), (left + pw, y)], fill=(70, 84, 92, 110), width=1)
        dr.text((left - 62, y - 8), f"{z:.1f}", fill=(200, 210, 215), font=font(13))
        z += zstep
    d = -math.floor(D / 5.0) * 5.0
    while d <= D:
        x = X(d)
        dr.line([(x, top), (x, top + ph)], fill=(70, 84, 92, 90), width=1)
        dr.text((x - 14, top + ph + 8), f"{d:+.0f}" if abs(d) > 1e-6 else "0",
                fill=(200, 210, 215), font=font(12))
        d += 5.0
    dr.rectangle([left, top, left + pw, top + ph], outline=(90, 104, 112), width=1)
    i = 0
    while i < n:
        if not covered[i]:
            i += 1
            continue
        j = i
        while j + 1 < n and covered[j + 1]:
            j += 1
        poly = [(X(ds[k]), Y(wz[k])) for k in range(i, j + 1)]
        poly += [(X(ds[k]), Y(gz[k])) for k in range(j, i - 1, -1) if np.isfinite(gz[k])]
        if len(poly) >= 3:
            dr.polygon(poly, fill=(38, 130, 190, 170))
        i = j + 1
    gline = [(X(ds[k]), Y(gz[k])) for k in range(n) if np.isfinite(gz[k])]
    if len(gline) > 1:
        dr.line(gline, fill=(214, 180, 120), width=4)
    wline = [(X(ds[k]), Y(wz[k])) for k in range(n) if np.isfinite(wz[k])]
    if len(wline) > 1:
        dr.line(wline, fill=(120, 220, 255), width=3)
    for k in range(1, n):
        if covered[k] != covered[k - 1]:
            x = X(ds[k])
            dr.line([(x, top), (x, top + ph)], fill=(255, 235, 140, 170), width=2)
            dr.text((x + 4, top + 6), "岸线", fill=(255, 235, 140), font=font(14))
    depth = (wz - gz)[covered & valid]
    if depth.size:
        dlabel = f"水深 min/median/max = {float(depth.min()):.2f}/{float(np.median(depth)):.2f}/{float(depth.max()):.2f}"
    else:
        dlabel = "本剖面无水"
    dr.text((left, H - 44), dlabel, fill=(160, 225, 250), font=font(15))
    dr.text((left + 560, H - 44), "棕线=最终地面  蓝线/蓝面=最终水面与水体", fill=(210, 210, 200), font=font(15))
    dr.text((left + pw // 2 - 150, H - 22), "距中心线横向距离 (世界单位)", fill=(190, 200, 210), font=font(14))
    dr.text((18, top + ph // 2 - 10), "z", fill=(190, 200, 210), font=font(16))
    im.save(out)



def load_alpha(path):
    im = Image.open(path).convert("RGBA")
    arr = np.asarray(im)
    return arr[:, :, 3].astype(np.float32) / 255.0


def render_alpha(run, snap, tris, grid, center, radius, out, title_text, alpha_path):
    W, H = 1500, 1050
    pos, scale = view_from_center(center, radius)
    cx, cy = center
    alpha = load_alpha(alpha_path)
    ah, aw = alpha.shape
    img = np.zeros((H, W), dtype=np.float32)
    local = tris_in_box(tris, grid, cx - radius, cy - radius, cx + radius, cy + radius)
    for t in local:
        pts = [pos(p[0], p[1]) for p in t["pts"]]
        xs = [p[0] for p in pts]; ys = [p[1] for p in pts]
        j0 = max(0, int(math.floor(min(xs)))); j1 = min(W - 1, int(math.ceil(max(xs))))
        i0 = max(0, int(math.floor(min(ys)))); i1 = min(H - 1, int(math.ceil(max(ys))))
        if j1 < j0 or i1 < i0:
            continue
        yy, xx = np.mgrid[i0:i1 + 1, j0:j1 + 1]
        # screen -> world
        wx = cx + (xx - W * 0.5) / scale
        wy = cy - (yy - H * 0.5) / scale
        a, b, c = t["pts"]
        det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(det) < 1e-9:
            continue
        u = ((wx - a[0]) * (c[1] - a[1]) - (wy - a[1]) * (c[0] - a[0])) / det
        v = ((b[0] - a[0]) * (wy - a[1]) - (b[1] - a[1]) * (wx - a[0])) / det
        inside = (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1 + 1e-4)
        if not inside.any():
            continue
        uv0 = (a[5], a[6]); uv1 = (b[5], b[6]); uv2 = (c[5], c[6])
        uu = u * uv1[0] + v * uv2[0] + (1 - u - v) * uv0[0]
        vv = u * uv1[1] + v * uv2[1] + (1 - u - v) * uv0[1]
        cc = np.clip(np.rint(uu * (aw - 1)).astype(np.int32), 0, aw - 1)
        rr = np.clip(np.rint(vv * (ah - 1)).astype(np.int32), 0, ah - 1)
        aa = alpha[rr, cc]
        sub = img[i0:i1 + 1, j0:j1 + 1]
        sub[inside] = np.maximum(sub[inside], aa[inside])
    # background = terrain-ish dark, alpha = white
    rgb = np.zeros((H, W, 3), dtype=np.float32)
    rgb[..., 0] = 20 + 200 * img
    rgb[..., 1] = 26 + 200 * img
    rgb[..., 2] = 30 + 200 * img
    im = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8))
    dr = ImageDraw.Draw(im)
    title(dr, title_text + " | white=opaque river_alpha_new (uv1), dark=transparent; global alpha, no R4.6 atlas")
    im.save(out)


def decal_layer(tex):
    if "sp_rill" in tex: return ("rill", (255, 140, 40))
    if "sp_silt" in tex: return ("silt", (200, 150, 70))
    if "sp_fringe" in tex: return ("fringe", (80, 190, 80))
    if "sp_delta" in tex: return ("delta", (190, 100, 220))
    return ("bank", (230, 210, 150))


def render_decals(snap, dec, center, radius, out, title_text):
    W, H = 1500, 1050
    pos, scale = view_from_center(center, radius)
    im = Image.new("RGBA", (W, H), (18, 24, 26, 255))
    dr = ImageDraw.Draw(im, "RGBA")
    hex_grid(dr, snap, pos, center[0], center[1], radius)
    texs = dec.get("textures", [])
    for dd in dec.get("decals", []):
        ti = dd["tex"][0] if dd.get("tex") else 0
        name = texs[ti] if ti < len(texs) else ""
        layer, col = decal_layer(name)
        vs = dd["verts"]
        for k in range(0, len(vs) - 2, 3):
            p = [pos(vs[k + j][0], vs[k + j][1]) for j in range(3)]
            dr.polygon(p, fill=col + (130,), outline=col + (200,))
    title(dr, title_text + " | decals: yellow=bank orange=rill ochre=silt green=fringe purple=delta")
    im.convert("RGB").save(out)


def render_decor(snap, dec, anchors, center, radius, out, title_text, ship=None):
    W, H = 1500, 1050
    pos, scale = view_from_center(center, radius)
    im = Image.new("RGBA", (W, H), (18, 24, 26, 255))
    dr = ImageDraw.Draw(im, "RGBA")
    hex_grid(dr, snap, pos, center[0], center[1], radius)
    # decorative layers only (not base bank)
    texs = dec.get("textures", [])
    for dd in dec.get("decals", []):
        ti = dd["tex"][0] if dd.get("tex") else 0
        name = texs[ti] if ti < len(texs) else ""
        if not any(k in name for k in ("sp_rill", "sp_silt", "sp_fringe", "sp_delta")):
            continue
        layer, col = decal_layer(name)
        vs = dd["verts"]
        for k in range(0, len(vs) - 2, 3):
            p = [pos(vs[k + j][0], vs[k + j][1]) for j in range(3)]
            dr.polygon(p, fill=col + (90,), outline=col + (160,))
    # all anchors: small yellow dots
    for (tx, ty), (dx, dy, z) in anchors.items():
        cx, cy = plot_center(snap, tx, ty)
        x, y = pos(cx + dx, cy + dy)
        if -20 <= x <= W + 20 and -20 <= y <= H + 20:
            dr.ellipse([x - 3, y - 3, x + 3, y + 3], fill=(255, 235, 80, 255))
    # ship schematic
    if ship:
        tx, ty, length, width, facing, unit_type = ship
        if (tx, ty) in anchors:
            cx, cy = plot_center(snap, tx, ty)
            dx, dy, z = anchors[(tx, ty)]
            ax, ay = cx + dx, cy + dy
            yaw = math.radians(150.0 - 60.0 * facing)
            ux, uy = math.cos(yaw), math.sin(yaw)
            vx, vy = -uy, ux
            corners = []
            for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                px = ax + sx * (length * 0.5) * ux + sy * (width * 0.5) * vx
                py = ay + sx * (length * 0.5) * uy + sy * (width * 0.5) * vy
                corners.append(pos(px, py))
            dr.polygon(corners, fill=(255, 70, 70, 130), outline=(255, 100, 100, 255))
            dr.line([pos(ax - ux * length * 0.5, ay - uy * length * 0.5), pos(ax + ux * length * 0.5, ay + uy * length * 0.5)], fill=(255, 230, 230, 255), width=2)
            dr.text((pos(ax, ay)[0] + 6, pos(ax, ay)[1] - 10), f"{unit_type} {length:.0f}x{width:.0f} facing={facing} (schematic)", fill=(255, 230, 230), font=font(13))
    title(dr, title_text + " | decor orange/ochre/green/purple; yellow dots=ship anchors; red=schematic full-ship footprint")
    im.convert("RGB").save(out)


def contact_sheet(images, out, title_text):
    # 2x2 at 1200x840
    tw, th = 1200, 840
    sheet = Image.new("RGB", (tw * 2, th * 2), (18, 24, 26))
    for i, (name, path) in enumerate(images):
        im = Image.open(path).convert("RGB").resize((tw, th), Image.Resampling.LANCZOS)
        dr = ImageDraw.Draw(im)
        dr.rectangle([0, 0, tw, 26], fill=(18, 22, 26))
        dr.text((8, 4), f"{title_text} | {name}", fill=(245, 245, 230), font=font(16))
        sheet.paste(im, ((i % 2) * tw, (i // 2) * th))
    sheet.save(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run-dir", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--case", action="append", default=[])
    ap.add_argument("--radius", type=float, default=95.0)
    ap.add_argument("--alpha-dds", default=r"F:/c5-64bit-work/decal_extract/river_alpha_new.dds")
    ap.add_argument("--ship", default="", help="tile_x,tile_y,length,width,facing,unit_type")
    ap.add_argument("--git-head", default="")
    ap.add_argument("--source-snapshot", default="", help="optional source snapshot JSON for tag/meshTag labels")
    ap.add_argument("--summary-only", action="store_true")
    args = ap.parse_args()
    run = Path(args.run_dir)
    outdir = Path(args.out_dir)
    outdir.mkdir(parents=True, exist_ok=True)
    snap, (base, stock_n, stem), verts, idx, tris, dec = load_run(run)
    grid = tri_grid(tris)
    # all Great River tile metrics
    metrics = []
    flags_by_tile = {}
    for p in snap["plots"]:
        if not p[2]:
            continue
        m = tile_metrics(snap, tris, grid, p[0], p[1])
        metrics.append(m)
        if m["flags"]:
            flags_by_tile[(p[0], p[1])] = m["flags"]
    anchors = compute_anchors(snap, tris, grid)
    ship = None
    if args.ship:
        parts = args.ship.split(",")
        if len(parts) == 6:
            ship = (int(parts[0]), int(parts[1]), float(parts[2]), float(parts[3]), int(parts[4]), parts[5])
    cases = []
    if args.case:
        for c in args.case:
            tx, ty = (int(v) for v in c.split(","))
            cases.append((f"{tx}_{ty}", tx, ty, ""))
    else:
        cases = CASES
    if not args.summary_only:
        for name, tx, ty, note in cases:
            center = plot_center(snap, tx, ty)
            radius = args.radius
            prefix = outdir / f"scene_{name}"
            render_water(run, snap, tris, grid, center, radius, str(prefix) + "_water.png",
                         f"R5 stage0 {name} ({tx},{ty}) tag={snap.get('tag')} mesh={snap.get('meshTag')} {note}", flags_by_tile)
            render_terrain(run, snap, center, radius, str(prefix) + "_terrain.png", f"R5 stage0 {name}")
            render_bed_depth(run, snap, tris, grid, center, radius, str(prefix) + "_bed_depth.png", f"R5 stage0 {name}")
            render_bank_distance(snap, tris, grid, center, radius, str(prefix) + "_bank_distance.png", f"R5 stage2B {name}")
            render_bank_profile(run, snap, tris, grid, center, radius, str(prefix) + "_bank_profile.png", f"R5 stage2B {name} 岸坡剖面")
            render_ships(snap, tris, grid, center, radius, str(prefix) + "_ships.png", f"R5 stage5A {name} 船舶锚点", ship=ship)
            if Path(args.alpha_dds).exists():
                render_alpha(run, snap, tris, grid, center, radius, str(prefix) + "_alpha.png",
                             f"R5 stage0 {name}", args.alpha_dds)
            render_decals(snap, dec, center, radius, str(prefix) + "_decals.png", f"R5 stage0 {name}")
            render_decor(snap, dec, anchors, center, radius, str(prefix) + "_decor.png",
                         f"R5 stage0 {name}", ship=ship)
            contact_sheet([
                ("water", str(prefix) + "_water.png"),
                ("terrain", str(prefix) + "_terrain.png"),
                ("alpha", str(prefix) + "_alpha.png"),
                ("decals", str(prefix) + "_decals.png"),
            ], str(prefix) + "_contact.png", f"R5 stage0 {name}")
            print("wrote", prefix)
    src = {}
    if args.source_snapshot and Path(args.source_snapshot).exists():
        ss = read_json(args.source_snapshot)
        src = {"source_snapshot_tag": ss.get("tag"), "source_mesh_tag": ss.get("meshTag")}
    summary = {
        "stage": "R5 stage0 baseline",
        "run_dir": str(run),
        "git_head": args.git_head,
        "snapshot_tag": snap.get("tag"),
        "mesh_tag": snap.get("meshTag"),
        **src,
        "mesh_stage": snap.get("meshStage"),
        "terrain_stage": snap.get("terrainStage"),
        "plan_stage": snap.get("planStage"),
        "map": [snap.get("mapW"), snap.get("mapH")],
        "great_tiles": len(metrics),
        "flag_counts": dict(Counter(f for m in metrics for f in m["flags"])),
        "flagged_tiles": [m for m in metrics if m["flags"]],
        "tiles": metrics,
        "ship": None,
        "thresholds": {
            "edge_only_suspect": "main_water_share < 0.08 and center_distance > 20",
            "missing_main": "no generated or mixed water inside the hex",
        },
        "limitations": [
            "Stage 0 only: draws current final mesh, no new geometry is generated.",
            "Alpha panel uses global river_alpha_new UVs; R4.6 local inlet atlas is not exported by this lab.",
            "Ship footprint is schematic unless the save is supplied; anchor is recomputed from generated triangles.",
            "Tile metrics use a 1.0 world-unit hex raster; flags are diagnostic, not an acceptance certificate.",
        ],
    }
    if ship:
        tx, ty, length, width, facing, unit_type = ship
        anchor = anchors.get((tx, ty))
        summary["ship"] = {
            "tile": [tx, ty], "unit_type": unit_type, "length": length, "width": width,
            "facing": facing, "yaw_deg": 150.0 - 60.0 * facing,
            "anchor_offset": [round(anchor[0], 3), round(anchor[1], 3)] if anchor else None,
            "anchor_z": round(anchor[2], 3) if anchor else None,
            "schematic": True,
        }
    (outdir / "scene_summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    import csv
    with open(outdir / "tiles.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["tx", "ty", "center_x", "center_y", "hex_area", "main_water_area",
                    "stock_water_area", "main_water_share", "center_distance",
                    "centerline_inside", "flags"])
        for m in metrics:
            w.writerow([m["tile"][0], m["tile"][1], m["center"][0], m["center"][1],
                        m["hex_area"], m["main_water_area"], m["stock_water_area"],
                        m["main_water_share"], m["center_distance"],
                        int(m["centerline_inside"]), ";".join(m["flags"])])
    print("wrote", outdir / "scene_summary.json")


if __name__ == "__main__":
    main()
