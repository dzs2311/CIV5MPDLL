#!/usr/bin/env python3
"""Offline ship-motion lab for the Great River ship fix.

The ship's root must move smoothly and stay close to the unit flag; it does not
have to sit on the river centreline.  The stock unit position arrives as a
stream of sample records; the models below turn that stream into a root
position rendered at ~60 fps:

  hold        latest stock root (what a pure stock-root override gives)
  interp10    linear interpolation of the records with a 10 ms delay
  follow300   interp10 followed with a 300 world-unit/s speed cap
  ema15       15 ms exponential smoothing of the stock root
  ab          alpha-beta predictor/corrector (a=0.5, b=0.15); predicts the next
              record from the current velocity, so there is almost no lag, and
              corrects only when a new record arrives

On the real trace the tool measures, at 60 fps:
  * sync error against the stock-record interpolation (the estimated flag path)
  * per-frame step, velocity change (acceleration) and stalls
and renders a comparison chart plus GIFs of hold vs alpha-beta, with the flag
at the stock position and the hull oriented by the yaw-only corridor model.
"""
from __future__ import annotations

import argparse
import bisect
import csv
import json
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

import r5_ship_yaw_sim as yawsim

D2R = math.pi / 180.0
SHIP_LEN = 26.85
SHIP_BEAM = SHIP_LEN * 0.42
FPS = 60.0
MOVING_SPEED = 20.0   # world units/s: below this the unit is treated as stopped


def font(size, mono=False):
    names = ("consola.ttf", "cour.ttf", "DejaVuSansMono.ttf") if mono else ("arial.ttf", "segoeui.ttf", "DejaVuSans.ttf")
    for name in names:
        try:
            return ImageFont.truetype(name, size)
        except Exception:
            pass
    return ImageFont.load_default()


def rel_ms(rows, t):
    return (t - rows[0]["time_ms"]) / 1000.0


def load_unit(path, unit_id=None):
    rows = []
    with open(path, encoding="utf-8", errors="ignore") as f:
        for row in csv.DictReader(f):
            try:
                for k in ("time_ms", "rootX", "rootY", "stepDist", "corridorS", "hitAlong", "hitDist",
                          "half", "blend", "corridorDir", "ds", "targetYaw", "yawCur", "outRootX",
                          "outRootY", "outYaw"):
                    row[k] = float(row[k])
                for k in ("owner", "id", "unitType", "flags", "plot", "onRiver", "hasRoot", "facing",
                          "reacquire", "corridorPath", "hitValid", "outRoot"):
                    row[k] = int(row[k])
                rows.append(row)
            except Exception:
                pass
    ids = []
    for r in rows:
        if r["id"] not in ids:
            ids.append(r["id"])
    if not ids:
        raise SystemExit("trace has no rows")
    if unit_id is None:
        if len(ids) > 1:
            print("multiple units in the trace, using the first; pass --unit to choose:", ids)
        unit_id = ids[0]
    out = [r for r in rows if r["id"] == unit_id]
    if not out:
        raise SystemExit("unit %s not in trace; ids=%s" % (unit_id, ids))
    return out


def build_records(rows):
    records = []
    for r in rows:
        if not r["hasRoot"]:
            continue
        if not records or r["stepDist"] > 0.001:
            if not records or (r["time_ms"] > records[-1][0] and
                               (abs(r["rootX"] - records[-1][1]) + abs(r["rootY"] - records[-1][2])) > 1e-6):
                records.append((r["time_ms"], r["rootX"], r["rootY"]))
    return records


def make_interp(records, gapmax=40.0):
    times = [r[0] for r in records]

    def interp(t):
        if t <= times[0]:
            return records[0][1], records[0][2]
        if t >= times[-1]:
            return records[-1][1], records[-1][2]
        hi = bisect.bisect_right(times, t)
        lo = hi - 1
        t0, x0, y0 = records[lo]
        t1, x1, y1 = records[hi]
        if t1 - t0 > gapmax:
            return x0, y0
        u = (t - t0) / (t1 - t0)
        return x0 + (x1 - x0) * u, y0 + (y1 - y0) * u

    return interp


class Model:
    """Frame-driven ship root filter (the same contract as the server extra)."""

    def __init__(self, kind, **kw):
        self.kind = kind
        self.kw = kw
        self.reset()

    def reset(self):
        self.x = self.y = None
        self.vx = self.vy = 0.0
        self.prevt = None
        self.hist = []
        self.pz = None

    def step(self, t, zx, zy, has_root=True):
        if not has_root:
            self.reset()
            return None
        teleport = self.pz is not None and math.hypot(zx - self.pz[0], zy - self.pz[1]) > 30.0
        if teleport:
            self.reset()
        self.pz = (zx, zy)
        dt = 0.0 if self.prevt is None else max(0.0, min(0.1, (t - self.prevt) / 1000.0))
        k = self.kind
        if k == "hold":
            x, y = zx, zy
        elif k == "ema":
            tau = self.kw.get("tau", 0.015)
            if self.x is None:
                x, y = zx, zy
                self.x, self.y = x, y
            else:
                a = 1.0 - math.exp(-dt / tau)
                self.x += (zx - self.x) * a
                self.y += (zy - self.y) * a
                x, y = self.x, self.y
        elif k == "ab":
            a = self.kw.get("a", 0.5)
            b = self.kw.get("b", 0.15)
            if self.x is None:
                x, y = zx, zy
                self.vx = self.vy = 0.0
            else:
                px, py = self.x + self.vx * dt, self.y + self.vy * dt
                ex, ey = zx - px, zy - py
                x, y = px + a * ex, py + a * ey
                if dt > 1e-5:
                    self.vx += b * ex / dt
                    self.vy += b * ey / dt
                vmax = self.kw.get("vmax", 0.0)
                if vmax > 0.0:
                    sp = math.hypot(self.vx, self.vy)
                    if sp > vmax:
                        self.vx *= vmax / sp
                        self.vy *= vmax / sp
                ov = self.kw.get("outvmax", 0.0)
                if ov > 0.0 and self.x is not None:
                    dx, dy = x - self.x, y - self.y
                    d = math.hypot(dx, dy)
                    lim = ov * dt
                    if d > lim and d > 1e-9:
                        x = self.x + dx * lim / d
                        y = self.y + dy * lim / d
            self.x, self.y = x, y
        elif k in ("interp", "follow"):
            d = self.kw.get("d", 10.0)
            target = self._interp_time(t - d)
            if target is None:
                target = (zx, zy) if self.x is None else (self.x, self.y)
            if k == "interp":
                self.x, self.y = target
            else:
                vmax = self.kw.get("vmax", 300.0)
                if self.x is None:
                    self.x, self.y = target
                else:
                    dx, dy = target[0] - self.x, target[1] - self.y
                    dist = math.hypot(dx, dy)
                    lim = vmax * dt
                    if dist > lim and dist > 1e-9:
                        self.x += dx * lim / dist
                        self.y += dy * lim / dist
                    else:
                        self.x, self.y = target
            x, y = self.x, self.y
        else:
            raise ValueError(k)
        self.hist.append((t, zx, zy))
        self.prevt = t
        return x, y

    def _interp_time(self, tt):
        h = self.hist
        if not h or tt > h[-1][0]:
            return None
        if tt <= h[0][0]:
            return h[0][1], h[0][2]
        for j in range(len(h) - 1, 0, -1):
            t1, x1, y1 = h[j]
            if t1 <= tt:
                t0, x0, y0 = h[j - 1]
                if t1 - t0 > 60.0 or t1 == t0:
                    return x0, y0
                u = (tt - t0) / (t1 - t0)
                return x0 + (x1 - x0) * u, y0 + (y1 - y0) * u
        return h[0][1], h[0][2]


MODELS = {
    "hold": lambda: Model("hold"),
    "interp10": lambda: Model("interp", d=10.0),
    "follow300": lambda: Model("follow", d=10.0, vmax=300.0),
    "ema15": lambda: Model("ema", tau=0.015),
    "ab": lambda: Model("ab", a=0.5, b=0.15),
}

COLORS = {
    "hold": (220, 40, 40),
    "interp10": (60, 110, 230),
    "follow300": (30, 150, 60),
    "ema15": (230, 140, 30),
    "ab": (20, 20, 20),
}
LABELS = {
    "hold": "hold (latest stock root)",
    "interp10": "interp 10 ms",
    "follow300": "interp 10 ms + 300 u/s",
    "ema15": "EMA 15 ms",
    "ab": "alpha-beta (a=.5, b=.15)",
}


def run_models(rows, specs=None):
    specs = specs or MODELS
    out = {}
    for name, mk in specs.items():
        m = mk()
        ser = []
        for r in rows:
            p = m.step(r["time_ms"], r["rootX"], r["rootY"], bool(r["hasRoot"]))
            ser.append(None if p is None else (r["time_ms"], p[0], p[1]))
        out[name] = ser
    return out


def sample_series(series, samples):
    valid = [s for s in series if s is not None]
    if not valid:
        return [None for _ in samples]
    ts = [s[0] for s in valid]
    res = []
    for t in samples:
        k = bisect.bisect_right(ts, t) - 1
        res.append(None if k < 0 else (valid[k][1], valid[k][2]))
    return res


def make_samples(rows):
    hr = [r for r in rows if r["hasRoot"]]
    if not hr:
        return []
    t0, t1 = hr[0]["time_ms"], hr[-1]["time_ms"]
    n = int((t1 - t0) / 1000.0 * FPS) + 1
    return [t0 + k * 1000.0 / FPS for k in range(n)]


def truth_speed(interp, t):
    a = interp(t - 2.0)
    b = interp(t + 2.0)
    return math.hypot(b[0] - a[0], b[1] - a[1]) / 0.004


def evaluate(rows, records, interp, samples, series):
    ser = sample_series(series, samples)
    steps, errs, accs = [], [], []
    stalls = 0
    prev = prevv = None
    moving = [truth_speed(interp, t) > MOVING_SPEED for t in samples]
    for k, (t, p) in enumerate(zip(samples, ser)):
        if p is None:
            prev = prevv = None
            continue
        if prev is not None:
            dt = (samples[k] - samples[k - 1]) / 1000.0
            d = math.hypot(p[0] - prev[0], p[1] - prev[1])
            v = d / dt if dt > 0 else 0.0
            active = moving[k] or (k > 0 and moving[k - 1])
            if active:
                steps.append(d)
                if moving[k] and d < 0.1:
                    stalls += 1
                if prevv is not None:
                    accs.append((v - prevv) / dt if dt > 0 else 0.0)
            prevv = v if active else None
        if moving[k]:
            tx, ty = interp(t)
            errs.append(math.hypot(p[0] - tx, p[1] - ty))
        prev = p
    ss, es, ac = sorted(steps), sorted(errs), sorted(abs(a) for a in accs)

    def q(a, f):
        return a[min(len(a) - 1, int(len(a) * f))] if a else 0.0

    return {
        "moving_frames": sum(moving),
        "err_mean": round(sum(es) / len(es), 2) if es else 0,
        "err_p90": round(q(es, 0.9), 2),
        "err_p99": round(q(es, 0.99), 2),
        "err_max": round(es[-1], 2) if es else 0,
        "step_p50": round(q(ss, 0.5), 2),
        "step_p90": round(q(ss, 0.9), 2),
        "step_p99": round(q(ss, 0.99), 2),
        "step_max": round(ss[-1], 2) if ss else 0,
        "step_gt6": sum(1 for s in ss if s > 6.0),
        "step_gt7": sum(1 for x in ss if x > 7.0),
        "step_gt8": sum(1 for x in ss if x > 8.0),
        "stall": stalls,
        "acc_p90": round(q(ac, 0.9)),
        "acc_p99": round(q(ac, 0.99)),
        "acc_max": round(ac[-1]) if ac else 0,
    }


def old_b_series(rows):
    """The trace build's old B output root (before this change): outRoot/outYaw."""
    out = []
    for r in rows:
        if not r["hasRoot"]:
            out.append(None)
        elif r.get("outRoot", 0):
            out.append((r["time_ms"], r["outRootX"], r["outRootY"]))
        else:
            out.append((r["time_ms"], r["rootX"], r["rootY"]))
    return out


def yaw_series(rows, rate_deg=720.0, speed_min=10.0, idle_snap=0.20):
    """Heading follows the actual direction of travel (the alpha-beta velocity).

    The old corridor-only target kept the stock facing off the Great River and
    could stay on one heading for a whole off-river leg; this target is valid on
    and off the river.  After the ship has rested for idle_snap seconds a new
    departure turns the bow to the new course at once (while stopped); while
    moving, the turn is rate-limited to rate_deg/s, and below speed_min the
    last heading is kept.
    """
    yaw_rate = rate_deg * D2R
    m = Model("ab", a=0.5, b=0.15)
    out = []
    yaw = target = None
    have = False
    moved = False
    idle = 0.0
    prevt = None
    for r in rows:
        t = r["time_ms"]
        dt = 0.0 if prevt is None else max(0.0, min(0.1, (t - prevt) / 1000.0))
        prevt = t
        rec = dict(r)
        if not r["hasRoot"]:
            have = False
            moved = False
            idle = 0.0
            yaw = target = None
            rec["simYaw"] = 0.0
            out.append(rec)
            continue
        m.step(t, r["rootX"], r["rootY"])
        stock_yaw = yawsim.facing_yaw(r["facing"])
        if not have:
            have = True
            yaw = stock_yaw
            target = stock_yaw
        sp = math.hypot(m.vx, m.vy)
        if sp >= speed_min:
            # model front is (sin yaw, -cos yaw); to point it along (vx, vy):
            new_target = math.atan2(m.vy, m.vx) + math.pi / 2.0
            snap = (not moved) or idle >= idle_snap
            target = new_target
            if snap:
                yaw = target
            else:
                diff = math.remainder(target - yaw, 2.0 * math.pi)
                mx = yaw_rate * dt
                yaw += max(-mx, min(mx, diff))
            moved = True
            idle = 0.0
        else:
            idle = min(idle + dt, 10.0)
            diff = math.remainder(target - yaw, 2.0 * math.pi)
            mx = yaw_rate * dt
            yaw += max(-mx, min(mx, diff))
        rec["simYaw"] = yaw
        rec["simYawTarget"] = target
        rec["simYawSpeed"] = sp
        out.append(rec)
    return out


def draw_time_panel(dr, box, title, samples, series_list, t_ref, ymax=None, ymin=0.0, rnd=1):
    x0, y0, w, h = box
    dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
    dr.text((x0 + 8, y0 - 20), title, fill=(20, 20, 20), font=font(14))
    # samples are absolute ms; t_ref is the trace's first time
    tt = [(t - t_ref) / 1000.0 for t in samples]
    xmin, xmax = tt[0], tt[-1]
    vals = [v for name, s in series_list for v in s if v is not None]
    if ymax is None:
        ymax = max(vals + [1.0])
    ymax = max(ymax, 0.1)

    def T(t, v):
        return (x0 + 44 + (t - xmin) / max(1e-9, xmax - xmin) * (w - 60),
                y0 + h - 20 - (v - ymin) / (ymax - ymin) * (h - 38))

    dr.text((x0 + 8, y0 + 4), f"{ymax:.1f}", fill=(110, 110, 110), font=font(12))
    dr.text((x0 + 8, y0 + h - 20), f"{ymin:.1f}", fill=(110, 110, 110), font=font(12))
    for name, vals2 in series_list:
        pts = [T(tt[i], v) for i, v in enumerate(vals2) if v is not None]
        if len(pts) > 1:
            dr.line(pts, fill=COLORS.get(name, (80, 80, 80)), width=2 if name in ("ab", "hold") else 1)
    dr.text((x0 + w - 110, y0 + h - 20), f"t={xmax:.1f}s", fill=(110, 110, 110), font=font(12))


def draw_route(dr, box, rows, records, interp, models, yaw_rows, t0, t1, title, show_legend=True):
    x0, y0, w, h = box
    dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
    dr.text((x0 + 8, y0 - 20), title, fill=(20, 20, 20), font=font(14))
    t0ms = rows[0]["time_ms"] + t0 * 1000.0
    t1ms = rows[0]["time_ms"] + t1 * 1000.0
    samples = [r["time_ms"] for r in rows if r["hasRoot"] and t0ms <= r["time_ms"] <= t1ms]
    if not samples:
        return
    pts = []
    # truth + models within window
    for t in samples:
        pts.append(interp(t))
    for name in models:
        ser = sample_series(models[name], samples)
        for p in ser:
            if p is not None:
                pts.append(p)
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    mnx, mxx = min(xs) - 15, max(xs) + 15
    mny, mxy = min(ys) - 15, max(ys) + 15
    sc = min((w - 40) / max(1e-6, mxx - mnx), (h - 40) / max(1e-6, mxy - mny))

    def P(x, y):
        return (x0 + 20 + (x - mnx) * sc, y0 + h - 20 - (y - mny) * sc)

    # truth path, on-river in green
    row_times = [r["time_ms"] for r in rows]
    prev_on = None
    run = []
    for t in samples:
        idx = bisect.bisect_right(row_times, t) - 1
        on = 1 <= idx < len(rows) and rows[idx]["onRiver"] == 1
        if prev_on is None or on != prev_on:
            if len(run) > 1:
                dr.line([P(*p) for p in run], fill=(120, 190, 135) if prev_on else (175, 175, 175), width=4)
            run = [run[-1]] if run else []
            prev_on = on
        run.append(interp(t))
    if len(run) > 1:
        dr.line([P(*p) for p in run], fill=(120, 190, 135) if prev_on else (175, 175, 175), width=4)
    for name in ("hold", "ema15", "interp10", "follow300", "ab"):
        if name not in models:
            continue
        ser = sample_series(models[name], samples)
        seq = [P(*p) for p in ser if p is not None]
        if len(seq) > 1:
            dr.line(seq, fill=COLORS[name], width=3 if name == "ab" else 1)
    if show_legend:
        ly = y0 + 10
        for name in ("hold", "interp10", "follow300", "ema15", "ab"):
            if name in models:
                dr.line([x0 + 14, ly + 6, x0 + 38, ly + 6], fill=COLORS[name], width=3 if name == "ab" else 2)
                dr.text((x0 + 44, ly), LABELS[name], fill=(30, 30, 30), font=font(12))
                ly += 18
    dr.text((x0 + w - 150, y0 + h - 26), "grey/on-river: stock path", fill=(100, 100, 100), font=font(12))


def chart(out_path, rows, records, interp, samples, models, summary, yaw_rows):
    W, H = 1800, 1180
    img = Image.new("RGB", (W, H), (250, 250, 248))
    dr = ImageDraw.Draw(img)
    dr.text((24, 12), "Real trace: ship ROOT motion models (root follows the unit flag, no river-centreline pull)", fill=(20, 20, 20), font=font(20))
    t_ref = rows[0]["time_ms"]
    step_series = {}
    err_series = {}
    tr = [interp(t) for t in samples]
    for name in models:
        ser = sample_series(models[name], samples)
        st, er = [], []
        prev = None
        for k, (t, p) in enumerate(zip(samples, ser)):
            mv = truth_speed(interp, t) > MOVING_SPEED
            if p is None:
                st.append(None); er.append(None); prev = None
                continue
            if prev is not None and (mv or (k > 0 and truth_speed(interp, samples[k - 1]) > MOVING_SPEED)):
                st.append(math.hypot(p[0] - prev[0], p[1] - prev[1]))
            else:
                st.append(None)
            er.append(math.hypot(p[0] - tr[k][0], p[1] - tr[k][1]) if mv else None)
            prev = p
        step_series[name] = st
        err_series[name] = er
    win = [i for i, t in enumerate(samples) if 0.0 <= (t - t_ref) / 1000.0 <= 20.0]
    samples_w = [samples[i] for i in win]
    step_w = {n: [step_series[n][i] for i in win] for n in models}
    err_w = {n: [err_series[n][i] for i in win] for n in models}
    draw_time_panel(dr, (30, 76, 860, 260), "per-frame root step at 60 fps (world units/frame), moving frames",
                    samples_w, [(n, step_w[n]) for n in models], t_ref)
    ymax_err = max([v for arr in err_series.values() for v in arr if v is not None] + [1.0])
    draw_time_panel(dr, (930, 76, 840, 260), "sync error vs flag (stock-record interpolation), world units",
                    samples_w, [(n, err_w[n]) for n in models], t_ref, ymax=ymax_err)
    # legend for the time panels
    lf = font(11)
    lx, ly = 930, 344
    for k, n in enumerate(models):
        if k == 3:
            lx, ly = 930, 362
        dr.line([lx, ly + 6, lx + 22, ly + 6], fill=COLORS[n], width=3 if n in ("ab", "hold") else 2)
        dr.text((lx + 28, ly), LABELS[n], fill=(30, 30, 30), font=lf)
        lx += 175
    # metrics table
    dr.text((32, 392), "Metrics at 60 fps (moving frames; step is world units per displayed frame, accel is world units/s^2)", fill=(20, 20, 20), font=font(14))
    cols = [("model", 40), ("err mean", 300), ("err p90", 390), ("err p99", 480), ("err max", 570), ("step p99", 670),
            ("step max", 760), ("step>6", 850), ("step>7", 940), ("step>8", 1030), ("stall", 1110), ("acc p90", 1190),
            ("acc p99", 1300), ("acc max", 1400)]
    mono = font(14, mono=True)
    yy = 422
    for name, x in cols:
        dr.text((x, yy), name, fill=(70, 70, 70), font=mono)
    yy += 24
    order = ["old B (trace)"] + [n for n in models]
    for name in order:
        s = summary.get(name)
        if s is None:
            continue
        vals = [name, f"{s['err_mean']:.2f}", f"{s['err_p90']:.2f}", f"{s['err_p99']:.2f}", f"{s['err_max']:.2f}",
                f"{s['step_p99']:.2f}", f"{s['step_max']:.2f}", str(s.get("step_gt6", 0)), str(s.get("step_gt7", 0)),
                str(s.get("step_gt8", 0)), str(s.get("stall", 0)), f"{s['acc_p90']}", f"{s['acc_p99']}", f"{s['acc_max']}"]
        for (_, x), v in zip(cols, vals):
            dr.text((x, yy), v, fill=(20, 20, 20) if name == "ab" else (60, 60, 60), font=mono)
        yy += 24
    dr.text((32, 616), "old B = the trace build's outRoot (partial corridor blend + root smoothing); it is the baseline that made the flag and model drift apart.", fill=(90, 90, 90), font=font(12))
    # route panels
    draw_route(dr, (30, 700, 1060, 420), rows, records, interp, models, yaw_rows, 0.2, 19.9,
               "stock root path (grey = off-river, green = on Great River) and the root models", show_legend=True)
    draw_route(dr, (1130, 700, 640, 420), rows, records, interp, models, yaw_rows, 15.6, 18.8,
               "zoom 15.6-18.8 s (fast stretch + reversal)", show_legend=False)
    img.save(out_path)


def ship_polygon(cx, cy, yaw, P):
    fx, fy = math.sin(yaw), -math.cos(yaw)
    rx, ry = math.cos(yaw), math.sin(yaw)
    hb = SHIP_BEAM * 0.5
    hl = SHIP_LEN * 0.5
    pts = []
    for sl, sb in ((1.0, 0.0), (0.45, 1.0), (-0.75, 0.85), (-1.0, 0.0), (-0.75, -0.85), (0.45, -1.0)):
        pts.append(P(cx + fx * hl * sl + rx * hb * sb, cy + fy * hl * sl + ry * hb * sb))
    return pts


def draw_flag(dr, x, y, color=(200, 170, 40)):
    dr.line([x, y, x, y - 24], fill=(90, 90, 90), width=2)
    dr.polygon([x, y - 24, x + 15, y - 19, x, y - 13], fill=color)


def gif(out_path, rows, records, interp, models, yaw_rows, t0, t1, fps, right_model, left_model="hold",
        title=None, bounds=None, width=1600, height=640):
    t_ref = rows[0]["time_ms"]
    t0ms = t_ref + t0 * 1000.0
    t1ms = t_ref + t1 * 1000.0
    # precompute model roots at 60fps samples over the whole trace
    samples_all = make_samples(rows)
    sampled = {n: sample_series(models[n], samples_all) for n in models}
    # time lookup for yaw rows and old-B
    row_times = [r["time_ms"] for r in rows]
    old_root = old_b_series(rows)

    def model_at(name, tt):
        k = bisect.bisect_right(samples_all, tt) - 1
        if k < 0:
            return None
        return sampled[name][k]

    def row_at(tt):
        k = bisect.bisect_right(row_times, tt) - 1
        return max(0, min(len(rows) - 1, k))

    def old_at(tt):
        k = row_at(tt)
        p = old_root[k]
        return None if p is None else (p[1], p[2])

    # bounds from truth + model roots in window
    if bounds is None:
        pts = []
        t = t0ms
        while t <= t1ms:
            pts.append(interp(t))
            for n in models:
                p = model_at(n, t)
                if p is not None:
                    pts.append(p)
            if left_model == "old":
                p = old_at(t)
                if p is not None:
                    pts.append(p)
            t += 20.0
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        bounds = (min(xs) - 25, max(xs) + 25, min(ys) - 25, max(ys) + 25)
    mnx, mxx, mny, mxy = bounds
    panels = [(left_model, "left"), (right_model, "right")]
    pw = (width - 40) // 2
    ph = height - 110
    f14, f16, f12 = font(14), font(16), font(12)
    frames_img = []
    n = max(1, int((t1 - t0) * fps))
    for k in range(n + 1):
        tt = t0 + k / fps
        tms = t_ref + tt * 1000.0
        truth = interp(tms)
        img = Image.new("RGB", (width, height), (250, 250, 248))
        dr = ImageDraw.Draw(img)
        dr.text((20, 10), title or "ship root motion: flag at the stock position, hull oriented by the river yaw model", fill=(20, 20, 20), font=f16)
        for pi, (name, side) in enumerate(panels):
            x0 = 20 + pi * (pw + 20)
            y0 = 50
            w, h = pw, ph
            dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
            sc = min((w - 40) / max(1e-6, mxx - mnx), (h - 40) / max(1e-6, mxy - mny))

            def P(x, y, x0=x0, y0=y0, w=w, h=h, sc=sc):
                return (x0 + 20 + (x - mnx) * sc, y0 + h - 20 - (y - mny) * sc)

            # truth trail (from t0 to tt), with on-river highlight
            trail = []
            t = t0ms
            while t <= tms:
                trail.append(interp(t))
                t += 12.0
            if len(trail) > 1:
                dr.line([P(*p) for p in trail], fill=(185, 185, 185), width=3)
            # model trail from t0
            mtrail = []
            t = t0ms
            while t <= tms:
                if name == "old":
                    p = old_at(t)
                else:
                    p = model_at(name, t)
                if p is not None:
                    mtrail.append(p)
                t += 12.0
            if len(mtrail) > 1:
                col = (220, 40, 40) if side == "left" else (20, 120, 40)
                dr.line([P(*p) for p in mtrail], fill=col, width=2)
            krow = row_at(tms)
            r = yaw_rows[krow]
            yaw = r["simYaw"]
            if name == "old":
                if r.get("outRoot", 0):
                    root = (r["outRootX"], r["outRootY"])
                    yaw = r.get("outYaw", 0.0) or yaw
                else:
                    root = (r["rootX"], r["rootY"])
                    yaw = yawsim.facing_yaw(r["facing"])
            else:
                root = model_at(name, tms)
                if root is None:
                    root = (r["rootX"], r["rootY"])
            # flag at the estimated flag position (record interpolation)
            fx, fy = P(*truth)
            draw_flag(dr, fx, fy)
            # old corridor centreline point (if the trace logged one)
            # ship hull at the model root
            rx, ry = P(*root)
            poly = ship_polygon(root[0], root[1], yaw, P)
            dr.polygon(poly, fill=(210, 225, 240) if name == "old" else (195, 235, 205), outline=(30, 30, 30))
            dr.ellipse([rx - 3, ry - 3, rx + 3, ry + 3], fill=(30, 30, 30))
            err = math.hypot(root[0] - truth[0], root[1] - truth[1])
            label = ("old B: outRoot + old yaw" if name == "old" else
                     ("hold (latest stock root)" if name == "hold" else "alpha-beta root + travel-direction yaw (new)"))
            dr.text((x0 + 12, y0 + 10), label, fill=(20, 20, 20), font=f14)
            dr.text((x0 + 12, y0 + h - 44), f"t={tt:.2f}s  err vs flag={err:.2f}  root=({root[0]:.1f},{root[1]:.1f})", fill=(30, 30, 30), font=f12)
            if name == "old":
                # show distance of old root from stock root for the same frame
                dstock = math.hypot(r["outRootX"] - r["rootX"], r["outRootY"] - r["rootY"]) if r.get("outRoot", 0) else 0.0
                dr.text((x0 + 12, y0 + h - 26), f"old root - stock root = {dstock:.2f}", fill=(120, 60, 60), font=f12)
            else:
                prev_tt = tt - 1.0 / fps
                if prev_tt >= t0:
                    pp = model_at(name, t_ref + prev_tt * 1000.0)
                    if pp is not None:
                        stp = math.hypot(root[0] - pp[0], root[1] - pp[1])
                        dr.text((x0 + 12, y0 + h - 26), f"root step per displayed frame = {stp:.2f}", fill=(40, 80, 40), font=f12)
        frames_img.append(img.convert("P", palette=Image.ADAPTIVE))
    frames_img[0].save(out_path, save_all=True, append_images=frames_img[1:], duration=int(1000 / fps), loop=0, optimize=False)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--trace", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--unit", type=int, default=None)
    ap.add_argument("--gif-fps", type=float, default=20.0)
    ap.add_argument("--yaw-rate", type=float, default=720.0, help="heading turn rate, deg/s")
    ap.add_argument("--heading-min-speed", type=float, default=10.0, help="below this speed keep the last heading")
    ap.add_argument("--no-gif", action="store_true")
    ap.add_argument("--no-gif-old", action="store_true")
    args = ap.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    rows = load_unit(args.trace, args.unit)
    records = build_records(rows)
    interp = make_interp(records)
    samples = make_samples(rows)
    models = run_models(rows)
    yaw_rows = yaw_series(rows, args.yaw_rate, args.heading_min_speed)
    summary = {}
    for name in models:
        summary[name] = evaluate(rows, records, interp, samples, models[name])
    # old B output baseline (only where hasRoot)
    old = old_b_series(rows)
    summary["old B (trace)"] = evaluate(rows, records, interp, samples, old)
    # print
    for name, s in summary.items():
        print(f"{name:14s} err mean {s['err_mean']:.2f} p90 {s['err_p90']:.2f} p99 {s['err_p99']:.2f} max {s['err_max']:.2f} | "
              f"step p99 {s['step_p99']:.2f} max {s['step_max']:.2f} (>6 {s['step_gt6']} >7 {s['step_gt7']} >8 {s['step_gt8']}) | "
              f"stall {s['stall']} | acc p90 {s['acc_p90']} p99 {s['acc_p99']} max {s['acc_max']}")
    chart(out / "root_models.png", rows, records, interp, samples, models, summary, yaw_rows)
    json.dump(summary, open(out / "root_summary.json", "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    if not args.no_gif:
        # full route: old B vs new (AB + yaw)
        gif(out / "ship_old_vs_new_full.gif", rows, records, interp, models, yaw_rows, 0.35, 19.9, args.gif_fps,
            "ab", left_model="old", title="real trace, full route: old B (outRoot + old yaw) vs new (alpha-beta root + travel-direction yaw)")
        # zoom A: start of the long bend (hold vs AB)
        gif(out / "ship_hold_vs_ab_bend.gif", rows, records, interp, models, yaw_rows, 4.4, 8.0, 30.0,
            "ab", left_model="hold", title="real trace 4.4-8.0 s: hold (latest stock root) vs alpha-beta root + travel-direction yaw")
        # zoom B: fast stretch + reversal
        gif(out / "ship_hold_vs_ab_fast.gif", rows, records, interp, models, yaw_rows, 15.8, 19.2, 30.0,
            "ab", left_model="hold", title="real trace 15.8-19.2 s: hold vs alpha-beta root + travel-direction yaw (flag at stock position)")


if __name__ == "__main__":
    main()
