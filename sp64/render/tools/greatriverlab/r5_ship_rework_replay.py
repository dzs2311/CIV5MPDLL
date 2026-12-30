#!/usr/bin/env python3
"""Causal XY/yaw replay of stage-5 Great River ship traces (Python stdlib only).

The trace has no producer clock: the first render row with a changed printed
stock XY is the inferred sample time. A repeat is not a fresh sample; before
the first sample and after the latest available sample the playhead holds. This
is not a replay of Z, visual ownership, geometry, or the in-game patch.
"""
from __future__ import annotations

import argparse
from bisect import bisect_right
import csv
from dataclasses import dataclass
from itertools import chain
import math
from pathlib import Path


DEFAULT_TRACE = Path("BuildTemp/RiverScene/stage5-trace-view/river-ship-trace-1318.csv")
WINDOWS = (
    (3.4, 3.88, "reported corner"),
    (2.88, 4.9, "first river leg"),
    (7.92, 10.4, "first off-river leg"),
    (63.6, 65.8, "later river leg"),
    (67.2, 69.4, "later off-river leg"),
    (63.4, 69.6, "later legs incl. stops/starts"),
)
XY = tuple[float, float]


@dataclass(frozen=True)
class Frame:
    t: float
    stock: XY
    old: XY
    stock_yaw: float
    old_yaw: float
    river: bool
    z: float | None


@dataclass(frozen=True)
class Pose:
    xy: XY
    yaw: float
    ahead: bool = False  # playhead strictly ahead of latest distinct sample
    chord_ahead: bool = False  # right side of heading chord exceeded sample history


def load(path, unit, gap):
    segments, cur = [], []
    with path.open(encoding="utf-8-sig", newline="") as file:
        rows = csv.DictReader(file)
        first = next(rows, None)
        if first is None:
            return segments
        origin = float(first["time_ms"])
        for r in chain((first,), rows):
            if int(r["id"]) != unit:
                continue
            t = round((float(r["time_ms"]) - origin) / 1000, 6)
            if cur and (r["hasRoot"] != "1" or r["rootTaken"] == "1" or t - cur[-1].t > gap):
                segments.append(cur)
                cur = []
            if r["hasRoot"] != "1" or r["rootTaken"] == "1":
                continue
            if cur and t <= cur[-1].t:
                raise ValueError(f"non-increasing timestamp for id={unit} at {t}s")
            stock = float(r["rootX"]), float(r["rootY"])
            stock_yaw = math.radians((150 - 60 * int(r["facing"])) % 360)
            if r["root"] == "1":
                old, z = (float(r["outRootX"]), float(r["outRootY"])), float(r["outRootZ"])
            else:
                old, z = stock, None
            old_yaw = float(r["yawOut"]) if r["heading"] == "1" else stock_yaw
            cur.append(Frame(t, stock, old, stock_yaw, old_yaw, r["onRiver"] == "1", z))
    if cur:
        segments.append(cur)
    return segments


def sub(a, b):
    return a[0] - b[0], a[1] - b[1]


def sample(times, points, t):
    right = bisect_right(times, t)
    if not right:
        return points[0]
    if right == len(times):
        return points[-1]
    a, b = points[right - 1], points[right]
    w = (t - times[right - 1]) / (times[right] - times[right - 1])
    return a[0] + (b[0] - a[0]) * w, a[1] + (b[1] - a[1]) * w


def wrap(rad):
    return math.remainder(rad, math.tau)


def replay(frames, delay, half, min_speed, yaw_rate, idle_anchor):
    times, points, result = [], [], []
    yaw = frames[0].stock_yaw
    prev = frames[0]
    for f in frames:
        if not points or points[-1] != f.stock:
            # Optional idle guard: don't retroactively draw a chord across a
            # long known stationary observation period on the first new sample.
            if points and f.t - times[-1] > idle_anchor and prev.t > times[-1]:
                times.append(prev.t)
                points.append(prev.stock)
            times.append(f.t)
            points.append(f.stock)
        play = f.t - delay
        xy = sample(times, points, play)
        dx, dy = sub(sample(times, points, play + half), sample(times, points, play - half))
        if math.hypot(dx, dy) / (2 * half) >= min_speed:
            target = math.atan2(dx, -dy)
            turn = wrap(target - yaw)
            limit = yaw_rate * (f.t - prev.t)
            yaw += max(-limit, min(limit, turn))
        result.append(Pose(xy, yaw, play > times[-1] + 1e-9, play + half > times[-1] + 1e-9))
        prev = f
    return result


def replay_kernel(frames, delay):
    """srv_river_ship_motion Samples + TurnToward, using trace XY.

    The CSV cannot recover live port/departure state. Its printed XY and our
    double precision differ slightly from the runtime's original float XY.
    """
    w, h = .010, .018
    times, points, result = [], [], []
    yaw = target = frames[0].stock_yaw
    prev_t = frames[0].t
    for f in frames:
        dist = math.dist(f.stock, points[-1]) if points else math.inf
        if dist >= 30:
            times.clear()
            points.clear()
            yaw = target = f.stock_yaw
        if dist > .0001:
            if points and f.t - times[-1] > .065:
                times.append(f.t - delay)
                points.append(points[-1])
            times.append(f.t)
            points.append(f.stock)
            times, points = times[-64:], points[-64:]
        play = f.t - delay
        a, p, b = (sample(times, points, play + d) for d in (-w, 0, w))
        xy = tuple((l + 2 * c + r) * .25 for l, c, r in zip(a, p, b))
        dx, dy = sub(sample(times, points, play + h), sample(times, points, play - h))
        if math.hypot(dx, dy) >= .36:
            target = math.atan2(dy, dx) + math.pi / 2
        dt = min(f.t - prev_t, .100)
        turn = wrap(target - yaw)
        step = turn * -math.expm1(-dt / .028)
        gain = min(1.0, max(0.0, (abs(math.degrees(turn)) - 24.0) / 40.0))
        limit = math.radians(300 + 600 * gain * gain * (3 - 2 * gain)) * dt
        yaw += turn if abs(turn) < .001 else max(-limit, min(limit, step))
        result.append(Pose(xy, yaw, play > times[-1] + 1e-9, play + h > times[-1] + 1e-9))
        prev_t = f.t
    return result


def uniform_speeds(frames, travel, poses):
    """Re-sample observed/replayed centers onto a global 60 Hz grid for comparison."""
    times, points = [f.t for f in frames], [p.xy for p in poses]
    out = []
    prev_xy = prev_speed = None
    prev_moving = False
    for tick in range(math.ceil(times[0] * 60), math.floor(times[-1] * 60) + 1):
        t = tick / 60
        xy = sample(times, points, t)
        right = bisect_right(times, t)
        i = min(right, len(times) - 1)
        if right > 0 and t - times[right - 1] <= times[i] - t:
            i = right - 1
        moving = travel[i] is not None
        if prev_xy is not None:
            speed = 60 * math.dist(xy, prev_xy)
            if moving and prev_moving and prev_speed is not None:
                out.append((t, abs(speed - prev_speed)))
            prev_speed = speed
        prev_moving, prev_xy = moving, xy
    return out


def percentile(values, q):
    if not values:
        return math.nan
    a = sorted(values)
    i = q * (len(a) - 1)
    lo, hi = math.floor(i), math.ceil(i)
    return a[lo] + (a[hi] - a[lo]) * (i - lo)


def ratio(count, n):
    return f"{100 * count / n:.1f}%" if n else "-"


def endpoint(pose, signed_half_len):
    return (pose.xy[0] + signed_half_len * math.sin(pose.yaw),
            pose.xy[1] - signed_half_len * math.cos(pose.yaw))


def metrics(batches, uniform, lo, hi, half_len):
    speed, dv, zero, sync, lateral, along, yaw_speed, yaw_delta, yaw_error, end_step = ([] for _ in range(10))
    ahead = chord_ahead = 0
    for frames, travel, poses in batches:
        prev_speed = None
        for i, (f, p) in enumerate(zip(frames, poses)):
            if not i:
                continue
            dt = f.t - frames[i - 1].t
            past = poses[i - 1]
            s = math.dist(p.xy, past.xy) / dt
            if lo <= f.t <= hi:
                delta = abs(math.degrees(wrap(p.yaw - past.yaw)))
                yaw_delta.append(delta)
                end_step.append(max(math.dist(endpoint(p, h), endpoint(past, h)) for h in (-half_len, half_len)))
                if travel[i] is not None:
                    speed.append(s)
                    zero.append(s < 1e-6)
                    if prev_speed is not None and travel[i - 1] is not None and lo <= frames[i - 1].t:
                        dv.append(abs(s - prev_speed))
                    ex, ey = sub(p.xy, f.stock)
                    ux, uy = travel[i]
                    sync.append(math.hypot(ex, ey))
                    lateral.append(abs(-ex * uy + ey * ux))
                    along.append(ex * ux + ey * uy)
                    yaw_speed.append(delta / dt)
                    yaw_error.append(abs(math.degrees(wrap(p.yaw - math.atan2(ux, -uy)))))
                    ahead += p.ahead
                    chord_ahead += p.chord_ahead
            prev_speed = s
    dv60 = [u for t, u in uniform if lo + 1 / 60 <= t <= hi]
    return (f"{percentile(speed, .5):7.1f} {percentile(dv, .9):8.1f} {percentile(dv60, .9):8.1f} "
            f"{ratio(sum(zero), len(speed)):>7} "
            f"{percentile(sync, .9):7.2f} {percentile(lateral, .9):7.2f} {percentile(along, .5):7.2f} "
            f"{percentile(yaw_speed, .9):8.1f} {percentile(yaw_error, .9):7.1f} {max(yaw_delta, default=math.nan):7.1f} "
            f"{max(end_step, default=math.nan):7.2f} {ratio(ahead, len(speed)):>7} {ratio(chord_ahead, len(speed)):>7}")


def stock_travel(frames, moving_speed):
    # Offline centered stock chord is solely a shared motion mask and local
    # along/cross reference for the metrics; it is not exposed to the replay.
    times, points = [f.t for f in frames], [f.stock for f in frames]
    result = []
    for f in frames:
        left, right = max(times[0], f.t - .05), min(times[-1], f.t + .05)
        dx, dy = sub(sample(times, points, right), sample(times, points, left))
        dist = math.hypot(dx, dy)
        result.append((dx / dist, dy / dist) if dist > moving_speed * (right - left) else None)
    return result


def parse_window(value):
    try:
        lo, hi = map(float, value.split(":"))
        if not (math.isfinite(lo) and math.isfinite(hi) and 0 <= lo < hi):
            raise ValueError
    except ValueError as e:
        raise argparse.ArgumentTypeError("window must be START:END with 0 <= start < end") from e
    return lo, hi, "custom"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("trace", type=Path, nargs="?", default=DEFAULT_TRACE)
    ap.add_argument("--unit", type=int, default=131086)
    ap.add_argument("--window", type=parse_window, action="append", help="global trace seconds START:END (repeatable)")
    ap.add_argument("--delay-ms", type=float, nargs="+", default=[20], help="plain-linear delay candidates")
    ap.add_argument("--kernel-delay-ms", type=float, nargs="+", default=[16, 20, 24],
                    help="current motion kernel with delay candidates (20 = runtime)")
    ap.add_argument("--chord-half-ms", type=float, default=12)
    ap.add_argument("--yaw-rate", type=float, default=720, help="heading turn limit in degrees/s; no snap")
    ap.add_argument("--yaw-min-speed", type=float, default=20, help="hold heading below this chord speed (units/s)")
    ap.add_argument("--moving-speed", type=float, default=20, help="shared motion threshold on a +/-50ms stock chord")
    ap.add_argument("--tracking-gap-ms", type=float, default=250, help="break/reset after gaps in tracked render rows")
    ap.add_argument("--idle-anchor-ms", type=float, default=None,
                    help="optional guard: after this long without changed XY, anchor a restart at the last old observation")
    ap.add_argument("--ship-length", type=float, default=26.85, help="reference length for bow/stern step; not carrier model length")
    args = ap.parse_args()
    positive = [args.chord_half_ms, args.yaw_rate, args.yaw_min_speed, args.moving_speed,
                args.tracking_gap_ms, args.ship_length]
    if args.idle_anchor_ms is not None:
        positive.append(args.idle_anchor_ms)
    if (any(not math.isfinite(a) or a <= 0 for a in positive)
            or any(not math.isfinite(d) or d < 0 for d in args.delay_ms)
            or any(not math.isfinite(d) or not 0 <= d <= 65 for d in args.kernel_delay_ms)):
        ap.error("numeric options must be finite and positive (delay may be zero)")
    segments = load(args.trace, args.unit, args.tracking_gap_ms / 1000)
    if not segments:
        ap.error(f"no tracked rows for unit {args.unit}")
    travel = [stock_travel(fs, args.moving_speed) for fs in segments]
    options = [("stock", [[Pose(f.stock, f.stock_yaw) for f in fs] for fs in segments]),
               ("recorded", [[Pose(f.old, f.old_yaw) for f in fs] for fs in segments])]
    for delay in args.delay_ms:
        options.append((f"lag {delay:g}ms", [replay(fs, delay / 1000, args.chord_half_ms / 1000,
                                                    args.yaw_min_speed, math.radians(args.yaw_rate),
                                                    math.inf if args.idle_anchor_ms is None else args.idle_anchor_ms / 1000)
                                              for fs in segments]))
    for delay in args.kernel_delay_ms:
        options.append((f"kernel {delay:g}", [replay_kernel(fs, delay / 1000) for fs in segments]))
    uniform = {name: [pair for fs, ts, ps in zip(segments, travel, poses) for pair in uniform_speeds(fs, ts, ps)]
               for name, poses in options}
    print(f"{args.trace} | unit {args.unit} | {sum(map(len, segments))} tracked rows in {len(segments)} segments")
    print(f"Delay candidates: {args.delay_ms} ms, chord +/-{args.chord_half_ms:g} ms, "
          f"yaw hold below {args.yaw_min_speed:g} units/s, turn cap {args.yaw_rate:g} deg/s; "
          f"idle-anchor ms: {args.idle_anchor_ms}")
    print(f"Kernel delays {args.kernel_delay_ms} ms: +/-10 ms on XY, +/-18 ms heading chord, 28 ms yaw decay, 300-900 deg/s cap.")
    print("Global trace time; moving subset = 100 ms centered stock chord > "
          f"{args.moving_speed:g} units/s. No extrapolation; 60 Hz column resamples emitted XY only.")
    print("Speed, |delta-speed|: units/s; sync/side/along: XY error vs simultaneous stock.")
    print("Yaw/s in deg/s; yaw error (degrees) vs. same-time stock chord; max yaw and bow/stern XY steps include stops.")
    print("Hold = playhead beyond latest distinct XY; R-clamp = heading chord right edge beyond latest XY.")
    windows = args.window or (WINDOWS if args.unit == 131086 else ()) + ((0, math.inf, "all tracked"),)
    for lo, hi, label in windows:
        n = fresh = moving = river = 0
        fresh_ms, frame_ms, z_steps = [], [], []
        for fs, ts in zip(segments, travel):
            last_fresh = None
            for i, f in enumerate(fs):
                inside = lo <= f.t <= hi
                if inside:
                    n += 1
                    moving += i > 0 and ts[i] is not None
                    river += f.river
                    if i:
                        prev = fs[i - 1]
                        frame_ms.append(1000 * (f.t - prev.t))
                        if f.z is not None and prev.z is not None:
                            z_steps.append(abs(f.z - prev.z))
                if i == 0 or f.stock != fs[i - 1].stock:
                    if inside and i:
                        fresh += 1
                        if last_fresh is not None and lo <= last_fresh:
                            fresh_ms.append(1000 * (f.t - last_fresh))
                    last_fresh = f.t
        if not n:
            print(f"\n{label} {lo:g}–{hi:g}s: no tracked rows")
            continue
        print(f"\n{label} {lo:g}-{hi:g}s: {n} rows ({moving} moving, {river} river), {fresh} changed XY; "
              f"frame dt median {percentile(frame_ms, .5):.2f} ms; fresh dt median/p90 "
              f"{percentile(fresh_ms, .5):.2f}/{percentile(fresh_ms, .9):.2f} ms; "
              f"recorded max |Z step| {max(z_steps, default=math.nan):.2f}")
        print("pose          speed50  dSpeed90 dSp60p90   zero%  sync90  side90 along50  yaw/s90  yErr90  yawMax  endMax   hold% R-clamp")
        for name, poses in options:
            line = metrics(zip(segments, travel, poses), uniform[name], lo, hi, args.ship_length / 2)
            print(f"{name:<13s}{line}")


if __name__ == "__main__":
    main()
