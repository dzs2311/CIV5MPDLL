#!/usr/bin/env python3
"""Synthetic stress tests for the Great River ship root filter.

The real trace is the primary evidence; the synthetic scenarios cover shapes
the trace does not exercise enough: constant-speed moves, bends, 90-degree
turns, reversals, stop-and-go, pauses, a coarse (20 ms) position stream and a
short feed hitch while moving.  Each scenario has a known continuous truth
path; the model only sees noisy/irregular samples of it and is sampled at
60 fps.

Run:
  python r5_ship_synth_lab.py --out-dir out
"""
from __future__ import annotations

import argparse
import csv
import math
import random
from pathlib import Path

from PIL import Image, ImageDraw

from r5_ship_motion_lab import Model, font, ship_polygon, draw_flag, MOVING_SPEED

SHIP_YAW = math.pi / 2.0   # bow along +x for these synthetic routes


def scenario(name):
    if name == "straight_120":
        return 5.0, lambda t: (120.0 * min(t, 3.0), 0.0)
    if name == "straight_300":
        return 4.0, lambda t: (300.0 * min(t, 2.0), 0.0)
    if name == "straight_600":
        return 3.0, lambda t: (600.0 * min(t, 1.5), 0.0)
    if name == "s_bend_150":
        def f(t):
            t = min(t, 4.0)
            x = 150.0 * t
            return x, 60.0 * math.sin(2.0 * math.pi * x / 300.0)
        return 5.0, f
    if name == "zigzag":
        segs = [(250.0, 0.0, 1.5), (0.0, 250.0, 1.5), (-250.0, 0.0, 1.5)]
        def f(t):
            x = y = 0.0
            for dx, dy, dur in segs:
                u = min(max(t, 0.0), dur)
                x += dx * u
                y += dy * u
                t -= dur
            return x, y
        return 6.0, f
    if name == "reverse":
        def f(t):
            if t <= 2.0:
                return 200.0 * t, 0.0
            if t <= 2.3:
                return 400.0, 0.0
            if t <= 4.3:
                return 400.0 - 200.0 * (t - 2.3), 0.0
            return 0.0, 0.0
        return 5.5, f
    if name == "stop_go":
        def f(t):
            if t <= 1.0:
                return 100.0 * t, 0.0
            if t <= 1.5:
                return 100.0, 0.0
            if t <= 2.5:
                return 100.0 + 300.0 * (t - 1.5), 0.0
            return 400.0, 0.0
        return 3.5, f
    if name == "pause":
        def f(t):
            if t <= 1.0:
                return 200.0 * t, 0.0
            if t <= 3.0:
                return 200.0, 0.0
            if t <= 4.0:
                return 200.0 + 200.0 * (t - 3.0), 0.0
            return 400.0, 0.0
        return 5.0, f
    if name in ("coarse_20ms", "burst_gap"):
        speed = 200.0 if name == "coarse_20ms" else 300.0
        return 4.0, lambda t, s=speed: (s * min(t, 3.0), 0.0)
    raise ValueError(name)


SCENARIOS = ["straight_120", "straight_300", "straight_600", "s_bend_150", "zigzag", "reverse", "stop_go",
             "pause", "coarse_20ms", "burst_gap"]
CHART_SCENARIOS = ["coarse_20ms", "burst_gap", "zigzag", "stop_go"]
MODELS = {
    "hold": lambda: Model("hold"),
    "interp10": lambda: Model("interp", d=10.0),
    "follow300": lambda: Model("follow", d=10.0, vmax=300.0),
    "ema15": lambda: Model("ema", tau=0.015),
    "ab": lambda: Model("ab", a=0.5, b=0.15),
}
COLORS = {"hold": (220, 40, 40), "ab": (20, 120, 40), "interp10": (60, 110, 230), "follow300": (30, 150, 60), "ema15": (230, 140, 30)}


def make_frames(name, seed=1):
    """Server ticks at ~166 Hz with alternating 3.2/9.4 ms; z is the latest record."""
    random.seed(seed)
    dur, fn = scenario(name)
    frames = []
    t = 0.0
    i = 0
    rec_t = None
    rec_z = None
    coarse = name == "coarse_20ms"
    gap = name == "burst_gap"
    while t <= dur * 1000.0:
        if coarse:
            if rec_t is None or t >= rec_t + 20.0 + random.uniform(-1.5, 1.5):
                rec_t = t
                rec_z = fn(t / 1000.0)
            z = rec_z
        elif gap and 1000.0 <= t < 1025.0:
            z = fn(0.999)
        elif gap and t >= 1025.0 and rec_t is not None and rec_t < 1025.0:
            z = fn(t / 1000.0)
            rec_t = t
        else:
            z = fn(t / 1000.0)
            rec_t = t
        rec_z = z
        frames.append((t, z))
        t += (3.2 if i % 2 == 0 else 9.4) + random.uniform(-0.3, 0.3)
        i += 1
    return frames, fn


def simulate(frames, mk):
    m = mk()
    out = []
    for t, (zx, zy) in frames:
        p = m.step(t, zx, zy, True)
        out.append((t, p[0], p[1]))
    return out


def sample_at_60(out, samples):
    import bisect
    ts = [o[0] for o in out]
    res = []
    for t in samples:
        k = bisect.bisect_right(ts, t) - 1
        k = max(0, min(len(out) - 1, k))
        res.append((out[k][1], out[k][2]))
    return res


def evaluate(fn, samples, ser):
    truth = [fn(t / 1000.0) for t in samples]
    n = len(samples)
    sp = [0.0] * n
    for k in range(1, n):
        sp[k] = math.hypot(truth[k][0] - truth[k - 1][0], truth[k][1] - truth[k - 1][1]) / ((samples[k] - samples[k - 1]) / 1000.0)
    steps, errs, accs = [], [], []
    stalls = 0
    prev = prevv = None
    for k, (t, p) in enumerate(zip(samples, ser)):
        mv = sp[k] > MOVING_SPEED
        if prev is not None:
            dt = (samples[k] - samples[k - 1]) / 1000.0
            d = math.hypot(p[0] - prev[0], p[1] - prev[1])
            v = d / dt
            active = mv or sp[k - 1] > MOVING_SPEED
            if active:
                steps.append(d)
                if mv and d < 0.1:
                    stalls += 1
                if prevv is not None:
                    accs.append((v - prevv) / dt)
            prevv = v if active else None
        if mv:
            errs.append(math.hypot(p[0] - truth[k][0], p[1] - truth[k][1]))
        prev = p
    ss, es, ac = sorted(steps), sorted(errs), sorted(abs(a) for a in accs)

    def q(a, f):
        return a[min(len(a) - 1, int(len(a) * f))] if a else 0.0

    return dict(stall=stalls, err_mean=round(sum(es) / len(es), 2) if es else 0, err_p90=round(q(es, 0.9), 2),
                err_max=round(es[-1], 2) if es else 0, step_max=round(ss[-1], 2) if ss else 0,
                step_p99=round(q(ss, 0.99), 2), acc_p90=round(q(ac, 0.9)), acc_max=round(ac[-1]) if ac else 0)


def chart(out_path, results):
    W, H = 1680, 1200
    img = Image.new("RGB", (W, H), (250, 250, 248))
    dr = ImageDraw.Draw(img)
    f12, f14, f16 = font(12), font(14), font(16)
    dr.text((20, 10), "Synthetic stress tests: root filters see a 166 Hz position stream, sampled at 60 fps", fill=(20, 20, 20), font=f16)
    dr.text((20, 38), "hold = latest record (red); alpha-beta a=0.5 b=0.15 (green); grey = continuous truth", fill=(80, 80, 80), font=f12)
    for si, name in enumerate(["coarse_20ms", "burst_gap"]):
        r = results[name]
        ybase = 80 + si * 300
        for col, key, title in ((0, "err", "sync error vs true path (world units)"), (1, "step", "per-frame step at 60 fps (world units)")):
            x0 = 30 + col * 830
            y0 = ybase
            w, h = 790, 240
            dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
            dr.text((x0 + 8, y0 - 18), f"{name}: {title}", fill=(20, 20, 20), font=f14)
            series = {}
            for mname in ("hold", "ab"):
                arr = r["series"][mname]
                vals = []
                for k, (t, p) in enumerate(zip(r["samples"], arr)):
                    if key == "err":
                        tr = r["fn"](t / 1000.0)
                        if r["moving"][k]:
                            vals.append(math.hypot(p[0] - tr[0], p[1] - tr[1]))
                        else:
                            vals.append(None)
                    else:
                        if k == 0:
                            vals.append(None)
                        else:
                            prev = arr[k - 1]
                            act = r["moving"][k] or r["moving"][k - 1]
                            vals.append(math.hypot(p[0] - prev[0], p[1] - prev[1]) if act else None)
                series[mname] = vals
            allv = [v for arr in series.values() for v in arr if v is not None] + [1.0]
            vmax = max(allv)
            tt = [(t - r["samples"][0]) / 1000.0 for t in r["samples"]]
            xmin, xmax = tt[0], tt[-1]
            for mname in ("hold", "ab"):
                pts = [(x0 + 40 + (tt[k] - xmin) / max(1e-6, xmax - xmin) * (w - 56),
                        y0 + h - 18 - (v / vmax) * (h - 32))
                       for k, v in enumerate(series[mname]) if v is not None]
                if len(pts) > 1:
                    dr.line(pts, fill=COLORS[mname], width=2 if mname == "hold" else 2)
            dr.text((x0 + 8, y0 + 4), f"{vmax:.1f}", fill=(110, 110, 110), font=f12)
            dr.text((x0 + 8, y0 + h - 18), "0", fill=(110, 110, 110), font=f12)
            dr.text((x0 + w - 105, y0 + h - 18), f"t={xmax:.1f}s", fill=(110, 110, 110), font=f12)
    # summary table over all scenarios
    mono = font(12, mono=True)
    dr.text((30, 680), "Synthetic scenarios (60 fps): hold vs alpha-beta; all five filters are in synth_summary.csv", fill=(20, 20, 20), font=f14)
    cols = [("scenario", 30), ("model", 200), ("stall", 300), ("err mean", 360), ("err p90", 430), ("err max", 500),
            ("step p99", 570), ("step max", 650), ("acc p90", 740), ("acc max", 850)]
    yy = 708
    for name, x in cols:
        dr.text((x, yy), name, fill=(70, 70, 70), font=mono)
    yy += 21
    for scen in SCENARIOS:
        for mname in ("hold", "ab"):
            row = results[scen]["metrics"][mname]
            vals = [scen, mname, str(row["stall"]), f"{row['err_mean']:.2f}", f"{row['err_p90']:.2f}", f"{row['err_max']:.2f}",
                    f"{row['step_p99']:.2f}", f"{row['step_max']:.2f}", str(row["acc_p90"]), str(row["acc_max"])]
            for (_, x), v in zip(cols, vals):
                dr.text((x, yy), v, fill=(20, 20, 20) if mname == "ab" else (60, 60, 60), font=mono)
            yy += 19
    dr.text((30, H - 30), "coarse_20ms: a record every ~20 ms; burst_gap: the position stream stops for 25 ms while the unit moves at 300 u/s.", fill=(70, 70, 70), font=f12)
    img.save(out_path)


def animation(out_path, name, frames, fn, out_hold, out_ab, samples, fps=30.0):
    t0 = 0.0
    t1 = frames[-1][0] / 1000.0
    # camera follows the unit: 160 x 64 world units around the true position
    W, H = 1500, 400
    pw, ph = 720, 290
    f12, f14, f16 = font(12), font(14), font(16)
    imgs = []
    n = int((t1 - t0) * fps)
    for k in range(n + 1):
        tt = t0 + k / fps
        tms = tt * 1000.0
        truth = fn(tt)
        img = Image.new("RGB", (W, H), (250, 250, 248))
        dr = ImageDraw.Draw(img)
        dr.text((20, 10), f"synthetic stress test: {name} - hold (left) vs alpha-beta (right), flag at the true path", fill=(20, 20, 20), font=f16)
        for pi, (label, ser) in enumerate((("hold (latest record)", out_hold), ("alpha-beta a=.5 b=.15", out_ab))):
            x0, y0 = 20 + pi * (pw + 25), 55
            dr.rectangle([x0, y0, x0 + pw, y0 + ph], outline=(180, 180, 180))
            sc = min((pw - 40) / 160.0, (ph - 40) / 64.0)

            def P(x, y, x0=x0, y0=y0, sc=sc, tx=truth[0], ty=truth[1]):
                return (x0 + 20 + (x - (tx - 120.0)) * sc, y0 + ph * 0.5 - (y - ty) * sc)

            # truth trail
            lo = max(t0, tt - 1.6)
            trail = [fn(lo + j * 0.005) for j in range(int((tt - lo) / 0.005) + 1)]
            if len(trail) > 1:
                dr.line([P(*p) for p in trail], fill=(185, 185, 185), width=3)
            # model trail up to tt
            mt = [(ser[j][1], ser[j][2]) for j in range(len(ser)) if ser[j][0] <= tms and ser[j][0] >= (lo * 1000.0)]
            j = sum(1 for s in ser if s[0] <= tms)
            if len(mt) > 1:
                dr.line([P(*p) for p in mt], fill=COLORS["hold"] if pi == 0 else COLORS["ab"], width=2)
            kk = max(0, j - 1)
            p = (ser[kk][1], ser[kk][2])
            fx, fy = P(*truth)
            draw_flag(dr, fx, fy)
            rx, ry = P(*p)
            poly = ship_polygon(p[0], p[1], SHIP_YAW, P)
            dr.polygon(poly, fill=(210, 225, 240) if pi == 0 else (195, 235, 205), outline=(30, 30, 30))
            err = math.hypot(p[0] - truth[0], p[1] - truth[1])
            dr.text((x0 + 12, y0 + 10), label, fill=(20, 20, 20), font=f14)
            dr.text((x0 + 12, y0 + ph - 24), f"t={tt:.2f}s  err={err:.2f}  root=({p[0]:.1f},{p[1]:.1f})", fill=(30, 30, 30), font=f12)
        imgs.append(img.convert("P", palette=Image.ADAPTIVE))
    imgs[0].save(out_path, save_all=True, append_images=imgs[1:], duration=int(1000 / fps), loop=0, optimize=False)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--no-gif", action="store_true")
    args = ap.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    results = {}
    rows = []
    for name in SCENARIOS:
        frames, fn = make_frames(name)
        t1 = frames[-1][0] / 1000.0
        n = int(t1 * 60.0) + 1
        samples = [k * 1000.0 / 60.0 for k in range(n)]
        outs = {}
        for mname, mk in MODELS.items():
            o = simulate(frames, mk)
            outs[mname] = o
            ser = sample_at_60(o, samples)
            met = evaluate(fn, samples, ser)
            rows.append(dict(scenario=name, model=mname, **met))
        moving = []
        for t in samples:
            a, b = fn((t - 2.0) / 1000.0), fn((t + 2.0) / 1000.0)
            moving.append(math.hypot(b[0] - a[0], b[1] - a[1]) / 0.004 > MOVING_SPEED)
        results[name] = dict(fn=fn, samples=samples, moving=moving,
                             series={m: sample_at_60(outs[m], samples) for m in ("hold", "ab")},
                             metrics={m: evaluate(fn, samples, sample_at_60(outs[m], samples)) for m in ("hold", "ab")})
    with open(out / "synth_summary.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)
    chart(out / "synth_curves.png", results)
    for r in rows:
        print(f"{r['scenario']:13s} {r['model']:9s} stall {r['stall']:3d} err mean {r['err_mean']:5.2f} p90 {r['err_p90']:5.2f} max {r['err_max']:6.2f} | step p99 {r['step_p99']:5.2f} max {r['step_max']:5.2f} | acc p90 {r['acc_p90']:6d} max {r['acc_max']:6d}")
    if not args.no_gif:
        frames, fn = make_frames("coarse_20ms")
        t1 = frames[-1][0] / 1000.0
        samples = [k * 1000.0 / 60.0 for k in range(int(t1 * 60.0) + 1)]
        oh = simulate(frames, MODELS["hold"])
        oa = simulate(frames, MODELS["ab"])
        animation(out / "synth_coarse.gif", "coarse_20ms (a record every ~20 ms, 200 u/s)", frames, fn, oh, oa, samples)


if __name__ == "__main__":
    main()
