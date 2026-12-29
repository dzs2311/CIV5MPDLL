#!/usr/bin/env python3
"""View the real in-game river-ship trace (river-ship-trace.csv).

The trace is written by the temporary diagnostic build of the GreatRiverShipScale
extra (one row per frame for boats near the river).  This script draws the real
"current" (B) behaviour -- the stock root steps, the ship's output steps, yaw,
blend, hit distance, corridor arc length, on-river flag -- and bow/stern/center
trails, plus GIFs of the on-river and off-river (reacquire) windows.
"""
from __future__ import annotations

import argparse
import csv
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

D2R = math.pi / 180.0


def font(size):
    for name in ("arial.ttf", "segoeui.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except Exception:
            pass
    return ImageFont.load_default()


def wrap_pi(a):
    return math.remainder(a, 2 * math.pi)


def facing_yaw(d):
    return ((150 - 60 * d) % 360) * D2R


def load_trace(path):
    rows = []
    with open(path, encoding="utf-8", errors="ignore") as f:
        for row in csv.DictReader(f):
            try:
                for k in ("time_ms", "rootX", "rootY", "stepDist", "corridorS", "hitAlong",
                          "hitDist", "half", "blend", "corridorDir", "ds", "targetYaw",
                          "yawCur", "outRootX", "outRootY", "outYaw"):
                    row[k] = float(row[k])
                for k in ("owner", "id", "unitType", "flags", "plot", "onRiver", "hasRoot",
                          "facing", "reacquire", "corridorPath", "hitValid", "outRoot"):
                    row[k] = int(row[k])
                rows.append(row)
            except Exception:
                pass
    return rows


def enrich(rows, half_len):
    t0 = rows[0]["time_ms"]
    prev = None
    for r in rows:
        r["t"] = (r["time_ms"] - t0) / 1000.0
        stock = facing_yaw(r["facing"]) if r["facing"] in range(6) else 0.0
        if r["outRoot"]:
            r["shipX"], r["shipY"], r["shipYaw"] = r["outRootX"], r["outRootY"], r["outYaw"]
            r["shown"] = 1
        elif r["hasRoot"]:
            r["shipX"], r["shipY"], r["shipYaw"] = r["rootX"], r["rootY"], stock
            r["shown"] = 1
        elif prev is not None:
            r["shipX"], r["shipY"], r["shipYaw"] = prev["shipX"], prev["shipY"], prev["shipYaw"]
            r["shown"] = 0
        else:
            r["shipX"], r["shipY"], r["shipYaw"] = r["rootX"], r["rootY"], stock
            r["shown"] = 0
        # corridor tangent (path order) when blend > 0.05
        r["corrYaw"] = None
        if r["blend"] > 0.05:
            delta = wrap_pi(r["targetYaw"] - stock) / r["blend"]
            r["corrYaw"] = stock + delta
        yaw = r["shipYaw"]
        fx, fy = math.sin(yaw), -math.cos(yaw)
        r["bowX"], r["bowY"] = r["shipX"] + fx * half_len, r["shipY"] + fy * half_len
        r["sternX"], r["sternY"] = r["shipX"] - fx * half_len, r["shipY"] - fy * half_len
        if prev is not None and prev["shown"] and r["shown"] and r["hasRoot"]:
            r["outStep"] = math.hypot(r["shipX"] - prev["shipX"], r["shipY"] - prev["shipY"])
        else:
            r["outStep"] = 0.0
        if prev is not None:
            r["yawDev"] = math.degrees(wrap_pi(yaw - r["corrYaw"])) if r["corrYaw"] is not None else 0.0
        else:
            r["yawDev"] = 0.0
        prev = r
    return rows


def window_for(rows, t0, t1, margin=10.0):
    sel = [r for r in rows if t0 <= r["t"] <= t1 and r["shown"]]
    pts = [(r["rootX"], r["rootY"]) for r in sel if r["hasRoot"]]
    pts += [(r["shipX"], r["shipY"]) for r in sel]
    pts += [(r["bowX"], r["bowY"]) for r in sel] + [(r["sternX"], r["sternY"]) for r in sel]
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    return min(xs) - margin, max(xs) + margin, min(ys) - margin, max(ys) + margin


def make_view(out_path, rows, t0, t1, title, half_len, zoom=None):
    W, H = 1600, 1050
    img = Image.new("RGB", (W, H), (250, 250, 248))
    dr = ImageDraw.Draw(img)
    f12, f14, f16, f20 = font(12), font(14), font(16), font(20)
    dr.text((20, 10), title, fill=(20, 20, 20), font=f20)
    sel = [r for r in rows if t0 <= r["t"] <= t1]
    mnx, mxx, mny, mxy = zoom if zoom else window_for(rows, t0, t1)
    # left: trajectory
    px0, py0, pw, ph = 30, 70, 760, 900
    dr.rectangle([px0, py0, px0 + pw, py0 + ph], outline=(180, 180, 180))
    sc = min((pw - 30) / max(1e-6, mxx - mnx), (ph - 30) / max(1e-6, mxy - mny))
    def P(x, y):
        return (px0 + 15 + (x - mnx) * sc, py0 + ph - 15 - (y - mny) * sc)
    # on-river shading as light dots along the root path
    for r in sel:
        if r["hasRoot"] and r["onRiver"]:
            cx, cy = P(r["rootX"], r["rootY"])
            dr.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], fill=(120, 210, 140))
    # stock root path
    root_pts = [P(r["rootX"], r["rootY"]) for r in sel if r["hasRoot"]]
    if len(root_pts) > 1:
        dr.line(root_pts, fill=(150, 150, 150), width=2)
    # ship center/bow/stern trails
    shown = [r for r in sel if r["shown"]]
    if len(shown) > 1:
        dr.line([P(r["shipX"], r["shipY"]) for r in shown], fill=(220, 40, 40), width=2)
        dr.line([P(r["bowX"], r["bowY"]) for r in shown], fill=(245, 140, 40), width=1)
        dr.line([P(r["sternX"], r["sternY"]) for r in shown], fill=(150, 40, 200), width=1)
    # mark output jumps > 3 units
    jumps = [r for r in shown if r["outStep"] > 3.0]
    for r in jumps:
        cx, cy = P(r["shipX"], r["shipY"])
        dr.ellipse([cx - 7, cy - 7, cx + 7, cy + 7], outline=(0, 0, 0), width=2)
    # a few ship outlines
    step = max(1, len(shown) // 12)
    for r in shown[::step]:
        yaw = r["shipYaw"]
        fx, fy = math.sin(yaw), -math.cos(yaw)
        nx, ny = math.cos(yaw), math.sin(yaw)
        hb = half_len * 0.42
        pts = [P(r["shipX"] + fx * half_len * sl + nx * hb * sb, r["shipY"] + fy * half_len * sl + ny * hb * sb)
               for sl, sb in ((1, 1), (1, -1), (-1, -1), (-1, 1))]
        dr.line(pts + [pts[0]], fill=(70, 70, 70), width=1)
    dr.text((px0 + 10, py0 + 10), "red=center, orange=bow, purple=stern; grey=stock root; green dots=on-river; black circles=outStep>3",
            fill=(40, 40, 40), font=f12)
    # right: time series
    x0, w = 820, 750
    panels = [
        (80, 220, "per-frame step (world units): stock root (grey) vs ship output (red)"),
        (350, 220, "yaw (deg): ship yaw (red) vs target yaw (blue)"),
        (620, 220, "blend (red) and hitDist/half (blue)"),
        (890, 180, "ship yaw - river tangent (deg)"),
    ]
    for (y0, h, ylab) in panels:
        dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
        dr.text((x0 + 8, y0 - 18), ylab, fill=(20, 20, 20), font=f14)
        vals = []
        if y0 == 80:
            for r in sel:
                vals += [r["stepDist"], r["outStep"]]
            def fn(r, k=0):
                return r["stepDist"] if k == 0 else r["outStep"]
            series = [(lambda r: r["stepDist"], (150, 150, 150)), (lambda r: r["outStep"], (220, 40, 40))]
        elif y0 == 350:
            for r in sel:
                vals += [r["shipYaw"] * 180 / math.pi, r["targetYaw"] * 180 / math.pi]
            series = [(lambda r: r["shipYaw"] * 180 / math.pi, (220, 40, 40)),
                      (lambda r: r["targetYaw"] * 180 / math.pi, (40, 90, 220))]
        elif y0 == 620:
            for r in sel:
                vals += [r["blend"], r["hitDist"] / max(1e-6, r["half"])]
            series = [(lambda r: r["blend"], (220, 40, 40)),
                      (lambda r: r["hitDist"] / max(1e-6, r["half"]), (40, 90, 220))]
        else:
            for r in sel:
                vals.append(r["yawDev"])
            series = [(lambda r: r["yawDev"], (220, 40, 40))]
        vmin, vmax = min(vals), max(vals)
        if vmax - vmin < 1e-6:
            vmax = vmin + 1
        dr.text((x0 + 8, y0 + 4), f"{vmax:.1f}", fill=(110, 110, 110), font=f12)
        dr.text((x0 + 8, y0 + h - 18), f"{vmin:.1f}", fill=(110, 110, 110), font=f12)
        def T(t, v):
            return (x0 + 42 + ((t - t0) / max(1e-6, t1 - t0)) * (w - 54),
                    y0 + h - 18 - ((v - vmin) / (vmax - vmin)) * (h - 34))
        for fn, col in series:
            dr.line([T(r["t"], fn(r)) for r in sel], fill=col, width=1)
        dr.text((x0 + w - 90, y0 + h - 18), f"t={t1 - t0:.1f}s", fill=(110, 110, 110), font=f12)
    dr.text((30, H - 30), f"ship length {2*half_len:.1f} world units; trace t={t0:.1f}..{t1:.1f}s; "
            "frames with outStep>3 are marked on the trajectory", fill=(90, 90, 90), font=f12)
    img.save(out_path)


def make_gif(out_path, rows, t0, t1, title, half_len, gif_fps=10.0):
    W, H = 1100, 760
    mnx, mxx, mny, mxy = window_for(rows, t0, t1)
    sc = min((W - 80) / max(1e-6, mxx - mnx), (H - 120) / max(1e-6, mxy - mny))
    def P(x, y):
        return (40 + (x - mnx) * sc, H - 60 - (y - mny) * sc)
    f14, f16 = font(14), font(16)
    # sample by time
    sel = [r for r in rows if t0 <= r["t"] <= t1]
    frames = []
    n = max(1, int((t1 - t0) * gif_fps))
    idx = 0
    for k in range(n + 1):
        tt = t0 + k / gif_fps
        while idx + 1 < len(sel) and sel[idx + 1]["t"] <= tt:
            idx += 1
        if not sel:
            continue
        cur = sel[idx]
        img = Image.new("RGB", (W, H), (250, 250, 248))
        dr = ImageDraw.Draw(img)
        dr.text((20, 10), title, fill=(20, 20, 20), font=f16)
        # root trail up to current
        seg = [r for r in sel[:idx + 1] if r["hasRoot"]]
        if len(seg) > 1:
            dr.line([P(r["rootX"], r["rootY"]) for r in seg], fill=(170, 170, 170), width=2)
        for r in seg:
            if r["onRiver"]:
                cx, cy = P(r["rootX"], r["rootY"])
                dr.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(120, 210, 140))
        shown = [r for r in sel[:idx + 1] if r["shown"]]
        if len(shown) > 1:
            dr.line([P(r["shipX"], r["shipY"]) for r in shown], fill=(220, 40, 40), width=2)
            dr.line([P(r["bowX"], r["bowY"]) for r in shown], fill=(245, 140, 40), width=1)
            dr.line([P(r["sternX"], r["sternY"]) for r in shown], fill=(150, 40, 200), width=1)
        # stock root dot
        if cur["hasRoot"]:
            cx, cy = P(cur["rootX"], cur["rootY"])
            dr.ellipse([cx - 4, cy - 4, cx + 4, cy + 4], fill=(90, 90, 90))
        # ship outline
        if cur["shown"]:
            yaw = cur["shipYaw"]
            fx, fy = math.sin(yaw), -math.cos(yaw)
            nx, ny = math.cos(yaw), math.sin(yaw)
            hb = half_len * 0.42
            pts = [P(cur["shipX"] + fx * half_len * sl + nx * hb * sb, cur["shipY"] + fy * half_len * sl + ny * hb * sb)
                   for sl, sb in ((1, 1), (1, -1), (-1, -1), (-1, 1))]
            dr.line(pts + [pts[0]], fill=(30, 30, 30), width=2)
            bx, by = P(cur["bowX"], cur["bowY"])
            sx, sy = P(cur["sternX"], cur["sternY"])
            dr.ellipse([bx - 4, by - 4, bx + 4, by + 4], fill=(230, 60, 40))
            dr.rectangle([sx - 4, sy - 4, sx + 4, sy + 4], fill=(40, 60, 220))
            cx, cy = P(cur["shipX"], cur["shipY"])
            dr.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(20, 20, 20))
        dr.text((20, H - 40), f"t={cur['t']:.2f}s  onRiver={cur['onRiver']}  blend={cur['blend']:.2f}  "
                f"rootStep={cur['stepDist']:.2f}  outStep={cur['outStep']:.2f}  yaw={math.degrees(cur['shipYaw']):.0f}",
                fill=(30, 30, 30), font=f14)
        frames.append(img.convert("P", palette=Image.ADAPTIVE))
    frames[0].save(out_path, save_all=True, append_images=frames[1:], duration=int(1000 / gif_fps), loop=0, optimize=False)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--trace", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--ship-length", type=float, default=26.85)
    ap.add_argument("--gif-fps", type=float, default=10.0)
    ap.add_argument("--no-gif", action="store_true")
    args = ap.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    rows = enrich(load_trace(args.trace), args.ship_length * 0.5)
    # time ranges: on-river segment (from the trace) and the off-river reacquire window
    on = [r for r in rows if r["onRiver"]]
    on0, on1 = (min(r["t"] for r in on), max(r["t"] for r in on)) if on else (0, 1)
    # the trace's on-river segment ends at the last onRiver row; use a bit more for context
    t0 = on0 - 0.5
    t1 = on1 + 1.0
    make_view(out / "trace_current_onriver.png", rows, t0, t1,
              f"real in-game trace: on-river segment (t={t0:.1f}..{t1:.1f}s)", args.ship_length * 0.5)
    if not args.no_gif:
        make_gif(out / "trace_current_onriver.gif", rows, t0, t1,
                 "real trace on-river (current B): root dot, ship, bow/stern/center trails", args.ship_length * 0.5,
                 gif_fps=args.gif_fps)
    # off-river reacquire window: around the 120-degree yaw deviation seen in the trace
    off0, off1 = 0.0, 0.0
    # find the largest |yawDev| after the on-river segment
    cand = [r for r in rows if r["t"] > on1 and abs(r["yawDev"]) > 5]
    if cand:
        off0 = min(r["t"] for r in cand) - 0.6
        off1 = max(r["t"] for r in cand) + 0.4
        make_view(out / "trace_current_offriver.png", rows, off0, off1,
                  f"real in-game trace: off-river / reacquire window (t={off0:.1f}..{off1:.1f}s)", args.ship_length * 0.5)
        if not args.no_gif:
            make_gif(out / "trace_current_offriver.gif", rows, off0, off1,
                     "real trace off-river reacquire (current B)", args.ship_length * 0.5, gif_fps=25.0)


if __name__ == "__main__":
    main()
