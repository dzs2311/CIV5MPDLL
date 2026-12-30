#!/usr/bin/env python3
"""Offline yaw-only river-ship simulation on the real in-game trace.

The model keeps the ship's ROOT at the stock root (the position the EXE gives
and the unit flag uses), so the flag and the model stay together; only the
ship's yaw follows the Great River corridor tangent (with a time blend at the
river boundary and a yaw-rate limit).  This is the candidate after the real
trace showed that moving the root to the corridor / smoothing it made the
model drift away from the flag.

Usage:
  python r5_ship_yaw_sim.py --trace river-ship-trace.csv --out-dir out --yaw-rate 200
"""
from __future__ import annotations

import argparse
import bisect
import collections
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


def wrap(a):
    return math.remainder(a, 2 * math.pi)


def facing_yaw(d):
    return math.radians((150 - 60 * d) % 360)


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


def build_corridor_yaw(rows):
    """path-order corridor yaw as a function of s, from rows with blend > 0.1."""
    bins = collections.defaultdict(list)
    for r in rows:
        if r["corridorS"] <= 0 or r["blend"] <= 0.1:
            continue
        stock = facing_yaw(r["facing"])
        delta = wrap(r["targetYaw"] - stock) / r["blend"]
        cy = stock + delta - (math.pi if r["corridorDir"] < 0 else 0.0)
        bins[round(r["corridorS"])].append((math.cos(cy), math.sin(cy), r["blend"]))
    tab = []
    for s in sorted(bins):
        arr = bins[s]
        sx = sum(a * w for a, _, w in arr)
        sy = sum(b * w for _, b, w in arr)
        tab.append((s, math.atan2(sy, sx)))
    ts = [t[0] for t in tab]
    ys = [t[1] for t in tab]
    uy = [ys[0]]
    for a in ys[1:]:
        uy.append(uy[-1] + wrap(a - uy[-1]))
    sm = []
    for i in range(len(ts)):
        lo = bisect.bisect_left(ts, ts[i] - 2.0)
        hi = bisect.bisect_right(ts, ts[i] + 2.0)
        sm.append(sum(uy[lo:hi]) / (hi - lo))
    return ts, sm


def corridor_yaw(ts, sm, s):
    i = bisect.bisect_left(ts, s)
    if i <= 0:
        return sm[0]
    if i >= len(ts):
        return sm[-1]
    a, b = ts[i - 1], ts[i]
    t = 0 if b == a else (s - a) / (b - a)
    return sm[i - 1] + (sm[i] - sm[i - 1]) * t


def simulate(rows, yaw_rate_deg=200.0, blend_time=0.30, s_speed=200.0):
    ts, sm = build_corridor_yaw(rows)
    yaw_rate = yaw_rate_deg * D2R
    # state
    lastMs = -1.0
    haveRoot = False
    lastX = lastY = 0.0
    idle = 0.0
    blendCur = 0.0
    haveS = False
    sCur = 0.0
    haveYaw = False
    yawCur = 0.0
    align = False
    out = []
    prevYaw = None
    for r in rows:
        dt = 0.0
        if lastMs >= 0 and r["time_ms"] >= lastMs:
            dt = max(0.0, min(0.1, (r["time_ms"] - lastMs) / 1000.0))
        lastMs = r["time_ms"]
        onRiver = r["onRiver"] == 1
        hasRoot = r["hasRoot"] == 1
        stepDist = 0.0
        if hasRoot:
            if haveRoot:
                dx = r["rootX"] - lastX
                dy = r["rootY"] - lastY
                stepDist = math.hypot(dx, dy)
            if stepDist > 0.05:
                idle = 0.0
            else:
                idle += dt
            lastX, lastY = r["rootX"], r["rootY"]
            haveRoot = True
        else:
            haveRoot = False
            haveS = False
            haveYaw = False
            blendCur = 0.0
            idle = 0.0
            prevYaw = None
        blendTarget = 1.0 if (hasRoot and onRiver) else 0.0
        if blendCur < blendTarget:
            blendCur = min(blendTarget, blendCur + (dt / blend_time if blend_time > 1e-6 else 1.0))
        elif blendCur > blendTarget:
            blendCur = max(blendTarget, blendCur - (dt / blend_time if blend_time > 1e-6 else 1.0))
        # corridor s (for the yaw target only; the root is untouched)
        if hasRoot and onRiver and r["corridorS"] > 0:
            targetS = r["corridorS"]
            if not haveS:
                sCur = targetS
                haveS = True
            else:
                d = targetS - sCur
                step = max(-s_speed * dt, min(s_speed * dt, d))
                sCur += step
        stockYaw = facing_yaw(r["facing"])
        if hasRoot and onRiver and haveS:
            cy = corridor_yaw(ts, sm, sCur) + (math.pi if r["corridorDir"] < 0 else 0.0)
            yawTarget = stockYaw + wrap(cy - stockYaw) * blendCur
            corrSigned = cy
        else:
            yawTarget = stockYaw
            corrSigned = None
        if hasRoot:
            if not haveYaw:
                haveYaw = True
                yawCur = stockYaw
            else:
                diff = wrap(yawTarget - yawCur)
                mx = yaw_rate * dt
                yawCur += max(-mx, min(mx, diff))
        else:
            yawCur = stockYaw
        # ship geometry: root = stock root (the flag's position)
        yaw = yawCur
        fx, fy = math.sin(yaw), -math.cos(yaw)
        half = 26.85 * 0.5
        r["simYaw"] = yaw
        r["simBowX"], r["simBowY"] = r["rootX"] + fx * half, r["rootY"] + fy * half
        r["simSternX"], r["simSternY"] = r["rootX"] - fx * half, r["rootY"] - fy * half
        r["corrSigned"] = corrSigned
        r["yawRate"] = 0.0 if prevYaw is None else math.degrees(wrap(yaw - prevYaw)) / dt if dt > 1e-5 else 0.0
        r["yawDev"] = math.degrees(wrap(yaw - corrSigned)) if corrSigned is not None else 0.0
        prevYaw = yaw
        out.append(r)
    return out


def window(rows, t0, t1, half_len, margin=12.0):
    sel = [r for r in rows if t0 <= (r["time_ms"] - rows[0]["time_ms"]) / 1000.0 <= t1 and r["hasRoot"]]
    pts = [(r["rootX"], r["rootY"]) for r in sel]
    pts += [(r["simBowX"], r["simBowY"]) for r in sel] + [(r["simSternX"], r["simSternY"]) for r in sel]
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    return min(xs) - margin, max(xs) + margin, min(ys) - margin, max(ys) + margin


def view(out_path, rows, t0, t1, title, half_len=26.85 * 0.5):
    t00 = rows[0]["time_ms"]
    sel = [r for r in rows if t0 <= (r["time_ms"] - t00) / 1000.0 <= t1]
    W, H = 1600, 1050
    img = Image.new("RGB", (W, H), (250, 250, 248))
    dr = ImageDraw.Draw(img)
    f12, f14, f16, f20 = font(12), font(14), font(16), font(20)
    dr.text((20, 10), title, fill=(20, 20, 20), font=f20)
    mnx, mxx, mny, mxy = window(rows, t0, t1, half_len)
    px0, py0, pw, ph = 30, 70, 760, 900
    dr.rectangle([px0, py0, px0 + pw, py0 + ph], outline=(180, 180, 180))
    sc = min((pw - 30) / max(1e-6, mxx - mnx), (ph - 30) / max(1e-6, mxy - mny))
    def P(x, y):
        return (px0 + 15 + (x - mnx) * sc, py0 + ph - 15 - (y - mny) * sc)
    for r in sel:
        if r["hasRoot"] and r["onRiver"]:
            cx, cy = P(r["rootX"], r["rootY"])
            dr.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(130, 210, 150))
    pts = [P(r["rootX"], r["rootY"]) for r in sel if r["hasRoot"]]
    if len(pts) > 1:
        dr.line(pts, fill=(150, 150, 150), width=2)
    if len(sel) > 1:
        dr.line([P(r["simBowX"], r["simBowY"]) for r in sel], fill=(245, 140, 40), width=2)
        dr.line([P(r["simSternX"], r["simSternY"]) for r in sel], fill=(150, 40, 200), width=2)
    shown = [r for r in sel if r["hasRoot"]]
    for r in shown[::max(1, len(shown) // 14)]:
        yaw = r["simYaw"]
        fx, fy = math.sin(yaw), -math.cos(yaw)
        nx, ny = math.cos(yaw), math.sin(yaw)
        hb = half_len * 0.42
        p = [P(r["rootX"] + fx * half_len * sl + nx * hb * sb, r["rootY"] + fy * half_len * sl + ny * hb * sb)
             for sl, sb in ((1, 1), (1, -1), (-1, -1), (-1, 1))]
        dr.line(p + [p[0]], fill=(60, 60, 60), width=1)
    dr.text((px0 + 10, py0 + 10), "grey=root/flag path (unchanged); orange=bow, purple=stern; green dots=on-river; outlines=ship every ~0.5 s",
            fill=(40, 40, 40), font=f12)
    # time series
    x0, w = 820, 750
    panels = [(80, 220, "yaw (deg): target (blue) vs ship yaw (red)"),
              (350, 220, "yaw rate (deg/s)"),
              (620, 220, "ship yaw - river tangent (deg)"),
              (890, 180, "root step per frame (world units): shared by flag and ship")]
    for y0, h, ylab in panels:
        dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
        dr.text((x0 + 8, y0 - 18), ylab, fill=(20, 20, 20), font=f14)
        vals = []
        for r in sel:
            if y0 == 80:
                vals += [r["simYaw"], r["corrSigned"] if r["corrSigned"] is not None else r["simYaw"]]
            elif y0 == 350:
                vals.append(r["yawRate"])
            elif y0 == 620:
                vals.append(r["yawDev"])
            else:
                vals.append(r["stepDist"])
        vmin, vmax = min(vals), max(vals)
        if vmax - vmin < 1e-6:
            vmax = vmin + 1
        dr.text((x0 + 8, y0 + 4), f"{vmax:.1f}", fill=(110, 110, 110), font=f12)
        dr.text((x0 + 8, y0 + h - 18), f"{vmin:.1f}", fill=(110, 110, 110), font=f12)
        def T(t, v):
            return (x0 + 42 + ((t - t0) / max(1e-6, t1 - t0)) * (w - 54),
                    y0 + h - 18 - ((v - vmin) / (vmax - vmin)) * (h - 34))
        if y0 == 80:
            dr.line([T((r["time_ms"] - t00) / 1000.0, r["corrSigned"] if r["corrSigned"] is not None else r["simYaw"]) for r in sel],
                    fill=(40, 90, 220), width=1)
            dr.line([T((r["time_ms"] - t00) / 1000.0, r["simYaw"]) for r in sel], fill=(220, 40, 40), width=1)
        elif y0 == 350:
            dr.line([T((r["time_ms"] - t00) / 1000.0, r["yawRate"]) for r in sel], fill=(220, 40, 40), width=1)
        elif y0 == 620:
            dr.line([T((r["time_ms"] - t00) / 1000.0, r["yawDev"]) for r in sel], fill=(220, 40, 40), width=1)
        else:
            dr.line([T((r["time_ms"] - t00) / 1000.0, r["stepDist"]) for r in sel], fill=(150, 150, 150), width=1)
        dr.text((x0 + w - 90, y0 + h - 18), f"t={t1 - t0:.1f}s", fill=(110, 110, 110), font=f12)
    img.save(out_path)


def gif(out_path, rows, t0, t1, title, gif_fps=10.0):
    t00 = rows[0]["time_ms"]
    sel = [r for r in rows if t0 <= (r["time_ms"] - t00) / 1000.0 <= t1]
    mnx, mxx, mny, mxy = window(rows, t0, t1, 26.85 * 0.5)
    W, H = 1100, 760
    sc = min((W - 80) / max(1e-6, mxx - mnx), (H - 120) / max(1e-6, mxy - mny))
    def P(x, y):
        return (40 + (x - mnx) * sc, H - 60 - (y - mny) * sc)
    f14, f16 = font(14), font(16)
    frames = []
    n = max(1, int((t1 - t0) * gif_fps))
    idx = 0
    for k in range(n + 1):
        tt = t0 + k / gif_fps
        while idx + 1 < len(sel) and (sel[idx + 1]["time_ms"] - t00) / 1000.0 <= tt:
            idx += 1
        cur = sel[idx]
        img = Image.new("RGB", (W, H), (250, 250, 248))
        dr = ImageDraw.Draw(img)
        dr.text((20, 10), title, fill=(20, 20, 20), font=f16)
        seg = sel[:idx + 1]
        if len(seg) > 1:
            dr.line([P(r["rootX"], r["rootY"]) for r in seg], fill=(180, 180, 180), width=2)
            dr.line([P(r["simBowX"], r["simBowY"]) for r in seg], fill=(245, 140, 40), width=1)
            dr.line([P(r["simSternX"], r["simSternY"]) for r in seg], fill=(150, 40, 200), width=1)
        for r in seg:
            if r["onRiver"]:
                cx, cy = P(r["rootX"], r["rootY"])
                dr.ellipse([cx - 2, cy - 2, cx + 2, cy + 2], fill=(130, 210, 150))
        # flag at the root
        if cur["hasRoot"]:
            cx, cy = P(cur["rootX"], cur["rootY"])
            dr.line([cx, cy, cx, cy - 22], fill=(90, 90, 90), width=2)
            dr.polygon([cx, cy - 22, cx + 12, cy - 17, cx, cy - 12], fill=(200, 170, 40))
        yaw = cur["simYaw"]
        fx, fy = math.sin(yaw), -math.cos(yaw)
        nx, ny = math.cos(yaw), math.sin(yaw)
        half = 26.85 * 0.5
        hb = half * 0.42
        p = [P(cur["rootX"] + fx * half * sl + nx * hb * sb, cur["rootY"] + fy * half * sl + ny * hb * sb)
             for sl, sb in ((1, 1), (1, -1), (-1, -1), (-1, 1))]
        dr.line(p + [p[0]], fill=(30, 30, 30), width=2)
        bx, by = P(cur["simBowX"], cur["simBowY"])
        sx, sy = P(cur["simSternX"], cur["simSternY"])
        dr.ellipse([bx - 4, by - 4, bx + 4, by + 4], fill=(230, 60, 40))
        dr.rectangle([sx - 4, sy - 4, sx + 4, sy + 4], fill=(40, 60, 220))
        dr.text((20, H - 40), f"t={(cur['time_ms']-t00)/1000.0:.2f}s  onRiver={cur['onRiver']}  "
                f"yaw={math.degrees(yaw):.0f}  rate={cur['yawRate']:+.0f} deg/s  "
                f"rootStep={cur['stepDist']:.2f}  (root = flag)", fill=(30, 30, 30), font=f14)
        frames.append(img.convert("P", palette=Image.ADAPTIVE))
    frames[0].save(out_path, save_all=True, append_images=frames[1:], duration=int(1000 / gif_fps), loop=0, optimize=False)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--trace", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--yaw-rate", type=float, default=200.0, help="maximum ship yaw rate, deg/s")
    ap.add_argument("--blend-time", type=float, default=0.30)
    ap.add_argument("--s-speed", type=float, default=200.0, help="arc-length follow speed for the yaw target")
    ap.add_argument("--gif-fps", type=float, default=10.0)
    ap.add_argument("--no-gif", action="store_true")
    args = ap.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    rows = load_trace(args.trace)
    rows = simulate(rows, args.yaw_rate, args.blend_time, args.s_speed)
    t0ref = rows[0]["time_ms"]
    on = [r for r in rows if r["onRiver"]]
    t_on0 = min((r["time_ms"] - t0ref) / 1000.0 for r in on) - 0.5
    t_on1 = max((r["time_ms"] - t0ref) / 1000.0 for r in on) + 1.0
    view(out / "yaw_only_onriver.png", rows, t_on0, t_on1,
         f"yaw-only model on the real trace: root = stock root (flag), yaw follows river (max {args.yaw_rate:.0f} deg/s)")
    if not args.no_gif:
        gif(out / "yaw_only_onriver.gif", rows, t_on0, t_on1,
            f"yaw-only model: root = flag (unchanged), yaw follows river ({args.yaw_rate:.0f} deg/s max)", args.gif_fps)
    # metrics on the on-river segment
    ons = [r for r in rows if r["onRiver"] and r["hasRoot"]]
    rates = [abs(r["yawRate"]) for r in ons]
    devs = [abs(r["yawDev"]) for r in ons]
    print(f"on-river frames {len(ons)}")
    print(f"max yaw rate {max(rates):.1f} deg/s, mean {sum(rates)/len(rates):.1f}")
    print(f"yaw dev vs river tangent: mean {sum(devs)/len(devs):.1f}, max {max(devs):.1f}, >30 {sum(1 for x in devs if x>30)}, >60 {sum(1 for x in devs if x>60)}")
    steps = [r["stepDist"] for r in rows if r["hasRoot"]]
    print(f"root step (flag+ship shared): max {max(steps):.2f}, >3 {sum(1 for x in steps if x>3)}")
    cur = [math.hypot(r["outRootX"] - r["rootX"], r["outRootY"] - r["rootY"]) for r in rows if r["outRoot"]]
    print(f"old trace outRoot-root distance: mean {sum(cur)/len(cur):.2f}, max {max(cur):.1f}")


if __name__ == "__main__":
    main()
