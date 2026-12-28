"""R4.4 diagnostics: compare raw / old-valley-restored / pass A / final height
and material fields produced by the lab with SP64_R4_STAGES=1.

Usage: python r4_4_stages.py --runs DIR [--out DIR] [--radius 160]
DIR contains one subdirectory per map, each holding river-snapshot-latest.json,
river-terrain-{raw,restored,passA,final}.bin and optional material maps.
"""
import argparse
import json
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HEX = [(0, -36.95), (32, -18.475), (32, 18.475), (0, 36.95),
       (-32, 18.475), (-32, -18.475)]
STEPS = ["raw", "restored", "passA", "final"]


def load_meta(run):
    with open(os.path.join(run, "river-snapshot-latest.json"), encoding="utf-8") as f:
        return json.load(f)


def hex_mask(cx, cy, px, py, world_w):
    dx = px - cx
    if world_w > 0:
        dx = dx - world_w * np.round(dx / world_w)
    dy = py - cy
    inside = np.ones(dx.shape, dtype=bool)
    for k in range(6):
        ax, ay = HEX[k]
        bx, by = HEX[(k + 1) % 6]
        ex, ey = bx - ax, by - ay
        inside &= (ex * (dy - ay) - ey * (dx - ax)) >= 0
    return inside


def tile_box(cx, cy, d):
    c0 = max(0, int(math.floor((cx - 42 + d["ox"]) / d["sx"])))
    c1 = min(d["samplesX"] - 1, int(math.ceil((cx + 42 + d["ox"]) / d["sx"])))
    r0 = max(0, int(math.floor((cy - 42 + d["oy"]) / d["sy"])))
    r1 = min(d["samplesY"] - 1, int(math.ceil((cy + 42 + d["oy"]) / d["sy"])))
    return r0, r1, c0, c1


def region_masks(d):
    """Exact hex membership for Great River and adjacent non-Great land tiles."""
    sx, sy = d["samplesX"], d["samplesY"]
    world_w = float(d.get("worldWidth", 0))
    plots = d["plots"]
    centers = {(p[0], p[1]): (p[5], p[6]) for p in plots}
    great_tiles = [(p[0], p[1]) for p in plots if p[2]]
    great_set = set(great_tiles)
    dq = [1, 1, 0, -1, -1, 0]
    dr = [0, -1, -1, 0, 1, 1]
    neighbor_tiles = set()
    for p in plots:
        x, y = p[0], p[1]
        if (x, y) in great_set or p[4] == 3:
            continue
        for k in range(6):
            ny = y + dr[k]
            if ny < 0 or ny >= d["mapH"]:
                continue
            nx = x - (y >> 1) + dq[k] + (ny >> 1)
            if d.get("wrapX", 1):
                nx %= d["mapW"]
            if (nx, ny) in great_set:
                neighbor_tiles.add((x, y))
                break
    masks = {}
    for name, tiles in (("great", great_tiles), ("neighbor", sorted(neighbor_tiles))):
        mask = np.zeros((sy, sx), dtype=bool)
        for t in tiles:
            cx, cy = centers[t]
            r0, r1, c0, c1 = tile_box(cx, cy, d)
            px = np.arange(c0, c1 + 1, dtype=np.float32) * d["sx"] - d["ox"]
            py = np.arange(r0, r1 + 1, dtype=np.float32) * d["sy"] - d["oy"]
            gx, gy = np.meshgrid(px, py)
            mask[r0:r1 + 1, c0:c1 + 1] |= hex_mask(cx, cy, gx, gy, world_w)
        masks[name] = mask
    return masks, great_tiles, neighbor_tiles


def load_h(run, name):
    p = os.path.join(run, name)
    if not os.path.exists(p):
        return None
    return np.fromfile(p, dtype="<u2")


def load_mat(run, name, sy, sx):
    p = os.path.join(run, name)
    if not os.path.exists(p):
        return None
    return np.fromfile(p, dtype=np.uint8).reshape(sy // 2, sx // 2)


def stage_stats(h, d, masks):
    sz = d["sz"]
    water_z = d["waterZ"]
    unit = sz / 256.0
    out = {}
    for a, b in zip(STEPS[:-1], STEPS[1:]):
        diff = h[b].astype(np.int16) - h[a].astype(np.int16)
        nz = diff != 0
        changed = int(np.count_nonzero(nz))
        out[f"{a}->{b}"] = {
            "changed": changed,
            "raised": int(np.count_nonzero(diff > 0)),
            "lowered": int(np.count_nonzero(diff < 0)),
            "mean_delta": round(float(diff.mean()) * unit, 5),
            "min_delta": round(float(diff.min()) * unit, 4),
            "max_delta": round(float(diff.max()) * unit, 4),
        }
    # final height below the global sea plane (inland leak check)
    zfinal = h["final"].astype(np.float32) * unit
    low = zfinal < water_z + 0.3
    out["final_below_waterz"] = {
        "total": int(np.count_nonzero(low)),
        "great": int(np.count_nonzero(low & masks["great"])),
        "neighbor": int(np.count_nonzero(low & masks["neighbor"])),
        "min_z_great": round(float(zfinal[masks["great"]].min()), 4),
        "min_z_all": round(float(zfinal.min()), 4),
    }
    # pass A below water (should be at or above final)
    za = h["passA"].astype(np.float32) * unit
    out["passA_below_waterz_great"] = int(np.count_nonzero((za < water_z + 0.3) & masks["great"]))
    return out


def mat_stats(mats, masks, d):
    out = {}
    if mats["raw"] is None:
        return out
    m = {k: v for k, v in mats.items() if v is not None}
    gm = masks["great"][::2, ::2]
    nm = masks["neighbor"][::2, ::2]
    for name, arr in m.items():
        total = int(arr.size)
        v37 = arr == 37
        out[name] = {
            "valley37_total": int(np.count_nonzero(v37)),
            "valley37_great": int(np.count_nonzero(v37 & gm)),
            "valley37_neighbor": int(np.count_nonzero(v37 & nm)),
            "valley37_other": int(np.count_nonzero(v37 & ~gm & ~nm)),
        }
    if "raw" in m and "final" in m:
        ch = m["raw"] != m["final"]
        out["changed_raw_final_total"] = int(np.count_nonzero(ch))
        out["changed_raw_final_great"] = int(np.count_nonzero(ch & gm))
    if "final" in m:
        fg = m["final"][gm]
        vals, cnt = np.unique(fg, return_counts=True)
        order = np.argsort(-cnt)[:8]
        out["final_great_materials"] = {int(vals[i]): int(cnt[i]) for i in order}
    return out


def hotspots(mats, d, great_tiles, neighbor_tiles):
    """Tile-level residual valley paint counts, raw vs final."""
    if mats["raw"] is None or mats["final"] is None:
        return []
    centers = {(p[0], p[1]): (p[5], p[6]) for p in d["plots"]}
    sy, sx = d["samplesY"], d["samplesX"]
    world_w = float(d.get("worldWidth", 0))
    rows = []
    for tag, tiles in (("great", great_tiles), ("neighbor", sorted(neighbor_tiles))):
        for t in tiles:
            cx, cy = centers[t]
            r0, r1, c0, c1 = tile_box(cx, cy, d)
            # material grid: sample at even rows/cols
            mr0, mr1 = r0 // 2, r1 // 2
            mc0, mc1 = c0 // 2, c1 // 2
            px = np.arange(mc0, mc1 + 1, dtype=np.float32) * 2 * d["sx"] - d["ox"]
            py = np.arange(mr0, mr1 + 1, dtype=np.float32) * 2 * d["sy"] - d["oy"]
            gx, gy = np.meshgrid(px, py)
            hm = hex_mask(cx, cy, gx, gy, world_w)
            raw = mats["raw"][mr0:mr1 + 1, mc0:mc1 + 1]
            fin = mats["final"][mr0:mr1 + 1, mc0:mc1 + 1]
            r37 = int(np.count_nonzero((raw == 37) & hm))
            f37 = int(np.count_nonzero((fin == 37) & hm))
            if r37 or f37:
                rows.append({"tile": [t[0], t[1]], "region": tag, "raw37": r37, "final37": f37})
    rows.sort(key=lambda r: (-r["final37"], -r["raw37"]))
    return rows


def font(size):
    for name in ("msyh.ttc", "arial.ttf"):
        try:
            return ImageFont.truetype("C:/Windows/Fonts/" + name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def render(run, d, mats, center, radius, path, title):
    W, H = 1400, 1000
    sx, sy, ox, oy = d["sx"], d["sy"], d["ox"], d["oy"]
    sz, water_z = d["sz"], d["waterZ"]
    cx, cy = center
    span = radius * 2.0
    scale = min(W / span, H / span)
    unit = sz / 256.0
    panels = []
    for name in STEPS:
        raw = np.fromfile(os.path.join(run, f"river-terrain-{name}.bin"), dtype="<u2").reshape(d["samplesY"], d["samplesX"])
        r0, r1, c0, c1 = tile_box(cx, cy, {**d, "sx": sx, "sy": sy, "ox": ox, "oy": oy})
        # widen box to cover the render area
        r0 = max(0, int(math.floor((cy - radius + oy) / sy)))
        r1 = min(d["samplesY"] - 1, int(math.ceil((cy + radius + oy) / sy)))
        c0 = max(0, int(math.floor((cx - radius + ox) / sx)))
        c1 = min(d["samplesX"] - 1, int(math.ceil((cx + radius + ox) / sx)))
        sub = raw[r0:r1 + 1, c0:c1 + 1].astype(np.float32) * unit
        hh, ww = sub.shape
        im = Image.new("RGB", (W, H), "#0c1720")
        arr = np.empty((hh, ww, 3), dtype=np.uint8)
        land = sub > water_z + 0.05
        base = np.clip(60 + (sub - 10.0) * 7.0, 0, 180).astype(np.int16)
        arr[..., 0] = np.where(land, base, 30)
        arr[..., 1] = np.where(land, base + 30, 75)
        arr[..., 2] = np.where(land, 50, 105)
        pim = Image.fromarray(arr).resize((int(ww * scale), int(hh * scale)), Image.BILINEAR)
        im.paste(pim, (0, 0))
        dr = ImageDraw.Draw(im, "RGBA")
        # hex grid
        for p in d["plots"]:
            if not p[2]:
                continue
            wx, wy = p[5], p[6]
            dx = wx - cx
            if d.get("wrapX", 1) and d.get("worldWidth"):
                dx -= d["worldWidth"] * round(dx / d["worldWidth"])
            if abs(dx) > radius + 80 or abs(wy - cy) > radius + 80:
                continue
            pts = [(W / 2 + (dx + hx) * scale, H / 2 - (wy - cy + hy) * scale) for hx, hy in HEX]
            dr.line(pts + [pts[0]], fill=(190, 190, 190, 90), width=1)
        # material overlays (stride 2 grid)
        if mats.get("raw") is not None:
            mr0, mr1 = max(0, r0 // 2), min(d["samplesY"] // 2 - 1, r1 // 2)
            mc0, mc1 = max(0, c0 // 2), min(d["samplesX"] // 2 - 1, c1 // 2)
            px = np.arange(mc0, mc1 + 1, dtype=np.float32) * 2 * sx - ox
            py = np.arange(mr0, mr1 + 1, dtype=np.float32) * 2 * sy - oy
            for stage, colour in (("raw", (255, 60, 60, 200)), ("final", (255, 230, 40, 220))):
                if mats.get(stage) is None:
                    continue
                sub_m = mats[stage][mr0:mr1 + 1, mc0:mc1 + 1]
                ys, xs = np.where(sub_m == 37)
                for yy, xx in zip(ys, xs):
                    wx = float(px[xx])
                    wy = float(py[yy])
                    dx = wx - cx
                    if d.get("wrapX", 1) and d.get("worldWidth"):
                        dx -= d["worldWidth"] * round(dx / d["worldWidth"])
                    if abs(dx) > radius or abs(wy - cy) > radius:
                        continue
                    X = W / 2 + dx * scale
                    Y = H / 2 - (wy - cy) * scale
                    dr.rectangle([X - 1, Y - 1, X + 1, Y + 1], fill=colour)
        dr.text((10, 8), f"{title} | {name} | red=raw valley37, yellow=final valley37",
                fill=(255, 255, 255), font=font(16))
        panels.append(im)
    sheet = Image.new("RGB", (W * 2, H * 2), "#0c1720")
    for i, im in enumerate(panels):
        sheet.paste(im, ((i % 2) * W, (i // 2) * H))
    sheet.save(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runs", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--radius", type=float, default=160.0)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    report = {}
    for name in sorted(os.listdir(a.runs)):
        run = os.path.join(a.runs, name, "mode1")
        if not os.path.exists(os.path.join(run, "river-terrain-final.bin")):
            continue
        d = load_meta(run)
        sy, sx = d["samplesY"], d["samplesX"]
        h = {}
        for st in STEPS:
            arr = load_h(run, f"river-terrain-{st}.bin")
            if arr is None:
                h = None
                break
            h[st] = arr.reshape(sy, sx)
        if h is None:
            print(name, "missing stages, skipped")
            continue
        masks, great_tiles, neighbor_tiles = region_masks(d)
        mats = {
            "raw": load_mat(run, "river-material-raw.mat", sy, sx),
            "restored": load_mat(run, "river-material-restored.mat", sy, sx),
            "final": load_mat(run, "river-terrain-final.mat", sy, sx),
        }
        if mats["final"] is None:
            mats["final"] = load_mat(run, "river-material-passA.mat", sy, sx)
        entry = {
            "plots": len(d["plots"]),
            "great_tiles": len(great_tiles),
            "neighbor_tiles": len(neighbor_tiles),
            "stages": stage_stats(h, d, masks),
            "materials": mat_stats(mats, masks, d),
        }
        if mats["raw"] is not None:
            entry["valley37_hotspots"] = hotspots(mats, d, great_tiles, neighbor_tiles)[:12]
        report[name] = entry
        # pick render center
        centers = {(p[0], p[1]): (p[5], p[6]) for p in d["plots"]}
        spot = entry.get("valley37_hotspots", [])
        if spot:
            ct = tuple(spot[0]["tile"])
        elif great_tiles:
            ct = great_tiles[len(great_tiles) // 2]
        else:
            ct = (d["mapW"] // 2, d["mapH"] // 2)
        render(run, d, mats, centers[ct], a.radius, os.path.join(a.out, f"stages_{name}.png"),
               f"{name} tile {ct[0]},{ct[1]}")
        print(name, "done", ct)
    with open(os.path.join(a.out, "r4_4_stages.json"), "w", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)
    print("wrote", os.path.join(a.out, "r4_4_stages.json"))


if __name__ == "__main__":
    main()
