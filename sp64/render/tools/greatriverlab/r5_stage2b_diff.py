#!/usr/bin/env python3
"""R5 stage-2B terrain difference preview.

Compares the final ground height of two replay runs (new minus base) and draws
a diverging heatmap per Great River tile. Blue = lowered (deeper/scoured),
orange = raised (shallower/sediment). Read-only; never touches the game.
"""
from __future__ import annotations

import argparse
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

import r5_scene_preview as r5

DIFF_STOPS = [
    (0.0, (16, 24, 60)),
    (0.25, (38, 96, 170)),
    (0.5, (90, 110, 120)),
    (0.75, (200, 130, 70)),
    (1.0, (120, 34, 24)),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base-run", required=True)
    ap.add_argument("--new-run", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--case", action="append", default=[])
    ap.add_argument("--radius", type=float, default=95.0)
    ap.add_argument("--range", type=float, default=0.6)
    args = ap.parse_args()
    base = Path(args.base_run)
    new = Path(args.new_run)
    outdir = Path(args.out_dir)
    outdir.mkdir(parents=True, exist_ok=True)
    snap = r5.read_json(new / "river-snapshot-latest.json")
    sx, sy, sz = snap["samplesX"], snap["samplesY"], snap["sz"]
    za = np.memmap(base / "river-terrain-final.bin", "<u2", "r", shape=(sy, sx)).astype(np.float32) * sz / 256.0
    zb = np.memmap(new / "river-terrain-final.bin", "<u2", "r", shape=(sy, sx)).astype(np.float32) * sz / 256.0
    diff = zb - za
    cases = []
    for c in args.case:
        tx, ty = (int(v) for v in c.split(","))
        cases.append((f"{tx}_{ty}", tx, ty))
    if not cases:
        cases = [(f"{p[0]}_{p[1]}", p[0], p[1]) for p in snap["plots"] if p[2]]
    W, H = 1200, 900
    radius = args.radius
    span = args.range
    lut = np.array([r5._lerp_color(k / 255.0, DIFF_STOPS) for k in range(256)], dtype=np.uint8)
    for name, tx, ty in cases:
        cx, cy = r5.plot_center(snap, tx, ty)
        xs = np.linspace(cx - radius, cx + radius, W, dtype=np.float32)
        ys = np.linspace(cy + radius, cy - radius, H, dtype=np.float32)
        cols = np.round((xs + snap["ox"]) / snap["sx"]).astype(int)
        rows = np.round((ys + snap["oy"]) / snap["sy"]).astype(int)
        if snap.get("wrapX"):
            cols %= sx
        cols = np.clip(cols, 0, sx - 1)
        rows = np.clip(rows, 0, sy - 1)
        sub = diff[rows[:, None], cols[None, :]]
        pts = [(cx + hx, cy + hy) for hx, hy in r5.HEX]

        def P(x, y):
            return (18 + (x - (cx - radius)) / (2 * radius) * W,
                    (cy + radius - y) / (2 * radius) * H)

        mask_im = Image.new("L", (W, H), 0)
        ImageDraw.Draw(mask_im).polygon([P(x, y) for x, y in pts], fill=255)
        hexmask = np.asarray(mask_im) > 0
        inside = sub[hexmask]
        span_case = max(0.15, min(0.8, float(np.percentile(np.abs(inside), 98))))
        t = np.clip((sub + span_case) / (2.0 * span_case), 0.0, 1.0)
        idx = np.clip((t * 255.0).astype(np.int32), 0, 255)
        rgb = lut[idx]
        im = Image.fromarray(rgb, "RGB")
        dr = ImageDraw.Draw(im, "RGBA")
        dr.text((18, 12), f"R5 stage2B 地形差异 (stage2B - stage2)  tile ({tx},{ty})", fill=(240, 240, 240), font=r5.font(22))
        dr.text((18, 46), f"蓝=地面降低（河床/岸坡更深）  橙=地面抬高（更浅）  显示范围 ±{span_case:.2f} 世界单位",
                fill=(205, 215, 220), font=r5.font(15))
        dr.line([P(x, y) for x, y in pts] + [P(*pts[0])], fill=(235, 235, 235, 190), width=2)
        dr.line([P(cx - 6, cy), P(cx + 6, cy)], fill=(255, 255, 255, 200), width=1)
        dr.line([P(cx, cy - 6), P(cx, cy + 6)], fill=(255, 255, 255, 200), width=1)
        changed = inside[np.abs(inside) > 1e-4]
        if changed.size:
            stats = f"格内变化采样 {changed.size} / {inside.size}；delta {changed.min():+.2f} .. {changed.max():+.2f}"
        else:
            stats = "格内无变化"
        dr.text((18, H - 74), stats, fill=(235, 235, 235), font=r5.font(16))
        # colour bar
        x0, y0, bw, bh = 18, H - 42, 520, 18
        for k in range(bw):
            col = r5._lerp_color(k / (bw - 1), DIFF_STOPS)
            dr.rectangle([x0 + k, y0, x0 + k, y0 + bh], fill=col)
        dr.text((x0, y0 - 20), f"-{span_case:.2f}", fill=(230, 230, 230), font=r5.font(13))
        dr.text((x0 + bw // 2 - 10, y0 - 20), "0", fill=(230, 230, 230), font=r5.font(13))
        dr.text((x0 + bw - 34, y0 - 20), f"+{span_case:.2f}", fill=(230, 230, 230), font=r5.font(13))
        path = outdir / f"diff_{name}.png"
        im.save(path)
        print("wrote", path)


if __name__ == "__main__":
    main()
