#!/usr/bin/env python3
"""Offline heading (bow direction) comparison on the real trace.

The ship's bow must point along the direction it is actually travelling, on and
off Great River plots.  The earlier yaw-only model used the corridor tangent
only on Great River plots and the stock facing elsewhere; off-river legs (and
reversals) therefore kept one heading while the ship moved in another direction.

Models compared (all with the same alpha-beta root):
  old B (trace)       : the trace build's outYaw (partial corridor blend)
  corridor yaw-only   : e18fd1b7 (corridor tangent on river, stock facing off it)
  movement yaw 200/300/360/450 : heading = alpha-beta velocity direction, rate limited;
                        last heading kept below 10 u/s
Deviation = angle between the ship's front and the stock-root travel direction
(stock record interpolation, +-3 ms), on frames with travel speed > 20 u/s.
"""
from __future__ import annotations

import bisect
import math
from pathlib import Path

from PIL import Image, ImageDraw

import r5_ship_motion_lab as L
import r5_ship_yaw_sim as Y

D2R = L.D2R
MOVING = 20.0


def actual_travel(interp, t):
    a = interp(t - 3.0)
    b = interp(t + 3.0)
    dx, dy = b[0] - a[0], b[1] - a[1]
    return math.hypot(dx, dy) / 0.006, math.atan2(dy, dx)


def old_b_yaw(rows):
    out = []
    for r in rows:
        if not r["hasRoot"]:
            out.append(None)
        elif r.get("outRoot", 0):
            out.append(r["outYaw"])
        else:
            out.append(L.yawsim.facing_yaw(r["facing"]))
    return out


def corridor_yaw(rows):
    rr = Y.simulate([dict(r) for r in rows], 200.0, 0.30, 200.0)
    return [r["simYaw"] for r in rr]


def movement_yaw(rows, rate=720.0):
    return [r["simYaw"] for r in L.yaw_series(rows, rate, 10.0)]


def metrics(rows, interp, yaws, name):
    devs, on, off = [], [], []
    clusters = []
    t0 = rows[0]["time_ms"]
    for r, y in zip(rows, yaws):
        if not r["hasRoot"] or y is None:
            continue
        speed, phi = actual_travel(interp, r["time_ms"])
        if speed < MOVING:
            continue
        d = math.degrees(math.remainder((y - math.pi / 2.0) - phi, 2.0 * math.pi))
        ad = abs(d)
        devs.append(ad)
        (on if r["onRiver"] else off).append(ad)
        if ad > 30.0:
            tt = (r["time_ms"] - t0) / 1000.0
            if not clusters or tt - clusters[-1][1] > 0.2:
                clusters.append([tt, tt, ad])
            else:
                clusters[-1][1] = tt
                clusters[-1][2] = max(clusters[-1][2], ad)
    d = sorted(devs)

    def q(f):
        return d[min(len(d) - 1, int(len(d) * f))] if d else 0.0

    return dict(name=name, n=len(d), mean=sum(d) / len(d) if d else 0, p90=q(0.9), p99=q(0.99),
                max=d[-1] if d else 0, gt30=sum(1 for x in d if x > 30), gt60=sum(1 for x in d if x > 60),
                on_mean=sum(on) / len(on) if on else 0, on_max=max(on) if on else 0,
                off_mean=sum(off) / len(off) if off else 0, off_max=max(off) if off else 0,
                clusters=clusters)


def chart(out_path, rows, interp, yaws, stats):
    W, H = 1800, 1000
    img = Image.new("RGB", (W, H), (250, 250, 248))
    dr = ImageDraw.Draw(img)
    f12, f14, f16, f20, mono = L.font(12), L.font(14), L.font(16), L.font(20), L.font(13, mono=True)
    dr.text((20, 10), "Real trace: ship bow direction vs the actual direction of travel", fill=(20, 20, 20), font=f20)
    dr.text((20, 42), "front = (sin yaw, -cos yaw); deviation is measured against the stock-root travel direction (record interpolation, +-3 ms)",
            fill=(80, 80, 80), font=f12)
    t0 = rows[0]["time_ms"]
    moving = []
    for r in rows:
        if not r["hasRoot"]:
            continue
        speed, phi = actual_travel(interp, r["time_ms"])
        if speed >= MOVING:
            moving.append((r, speed, phi))
    xs = [(r["time_ms"] - t0) / 1000.0 for r, _, _ in moving]
    xmin, xmax = xs[0], xs[-1]

    def panel(y0, h):
        dr.rectangle([30, y0, 1770, y0 + h], outline=(180, 180, 180))
        # shade the on-river periods
        prev = None
        start = None
        for r in rows:
            on = r["onRiver"] == 1
            tt = (r["time_ms"] - t0) / 1000.0
            if prev is None:
                prev, start = on, tt
            elif on != prev:
                if prev and tt > xmin:
                    xa = 30 + 44 + (max(xmin, start) - xmin) / (xmax - xmin) * 1670
                    xb = 30 + 44 + (min(xmax, tt) - xmin) / (xmax - xmin) * 1670
                    dr.rectangle([xa, y0 + 1, xb, y0 + h - 1], fill=(238, 247, 238))
                prev, start = on, tt
        if prev:
            xa = 30 + 44 + (max(xmin, start) - xmin) / (xmax - xmin) * 1670
            dr.rectangle([xa, y0 + 1, 1770, y0 + h - 1], fill=(238, 247, 238))
        return y0

    def T(t, v, y0, h, vmin, vmax):
        return (30 + 44 + (t - xmin) / (xmax - xmin) * 1670, y0 + h - 18 - (v - vmin) / (vmax - vmin) * (h - 34))

    # top: front direction (wrapped -180..180) vs travel direction
    y0, h = 92, 258
    panel(y0, h)
    dr.text((40, y0 - 20), "bow front angle (deg, wrapped -180..180): actual travel (grey) vs yaw models", fill=(20, 20, 20), font=f14)
    for v in (-180, -90, 0, 90, 180):
        yy = T(xmin, v, y0, h, -180, 180)[1]
        dr.line([30 + 40, yy, 1770, yy], fill=(230, 230, 230), width=1)
        dr.text((8, yy - 7), str(v), fill=(110, 110, 110), font=f12)
    travel_pts = []
    for r, speed, phi in moving:
        tt = (r["time_ms"] - t0) / 1000.0
        a = math.degrees(math.remainder(phi, 2 * math.pi))
        travel_pts.append(T(tt, a, y0, h, -180, 180))
    if len(travel_pts) > 1:
        dr.line(travel_pts, fill=(170, 170, 170), width=1)
    for label, yaws2, col in (("corridor yaw-only (e18fd1b7)", yaws["corridor"], (60, 110, 230)),
                              ("movement yaw 720 deg/s (snap after rest)", yaws["move720"], (20, 130, 40))):
        pts = []
        for k, r in enumerate(rows):
            if not r["hasRoot"]:
                continue
            y = yaws2[k]
            if y is None:
                continue
            tt = (r["time_ms"] - t0) / 1000.0
            pts.append(T(tt, math.degrees(math.remainder(y - math.pi / 2.0, 2 * math.pi)), y0, h, -180, 180))
        if len(pts) > 1:
            dr.line(pts, fill=col, width=1)
    # bottom: deviation magnitude
    y0, h = 420, 280
    panel(y0, h)
    dr.text((40, y0 - 20), "|bow front - travel direction| (degrees), moving frames; green band = on Great River plot", fill=(20, 20, 20), font=f14)
    for v in (0, 30, 60, 90, 120, 150, 180):
        yy = T(xmin, v, y0, h, 0, 180)[1]
        dr.line([30 + 40, yy, 1770, yy], fill=(230, 230, 230), width=1)
        dr.text((8, yy - 7), str(v), fill=(110, 110, 110), font=f12)
    for label, yaws2, col in (("old B (trace outYaw)", yaws["oldb"], (220, 40, 40)),
                              ("corridor yaw-only (e18fd1b7)", yaws["corridor"], (60, 110, 230)),
                              ("movement yaw 720 deg/s (snap after rest)", yaws["move720"], (20, 130, 40))):
        pts = []
        for k, r in enumerate(rows):
            if not r["hasRoot"] or yaws2[k] is None:
                continue
            speed, phi = actual_travel(interp, r["time_ms"])
            if speed < MOVING:
                continue
            tt = (r["time_ms"] - t0) / 1000.0
            dev = abs(math.degrees(math.remainder((yaws2[k] - math.pi / 2.0) - phi, 2.0 * math.pi)))
            pts.append(T(tt, dev, y0, h, 0, 180))
        if len(pts) > 1:
            dr.line(pts, fill=col, width=1)
    dr.text((40, 716), "legend: red = old B (trace), blue = corridor yaw-only (e18fd1b7), green = movement yaw 720 / snap at departure (new); grey = actual travel direction",
            fill=(40, 40, 40), font=f12)
    # table
    dr.text((30, 760), "Deviation from travel direction on moving frames (deg):", fill=(20, 20, 20), font=f14)
    cols = [("model", 30), ("n", 330), ("mean", 390), ("p90", 460), ("p99", 530), ("max", 600), (">30", 660), (">60", 720),
            ("on-river mean/max", 790), ("off-river mean/max", 990), ("|dev|>30 clusters (t0-t1, max)", 1200)]
    yy = 788
    for name, x in cols:
        dr.text((x, yy), name, fill=(70, 70, 70), font=mono)
    yy += 22
    for key in ("oldb", "corridor", "move360", "move540", "move720", "move900"):
        s = stats[key]
        cl = ", ".join(f"{a:.1f}-{b:.1f}({mx:.0f})" for a, b, mx in s["clusters"])
        vals = [s["name"], str(s["n"]), f"{s['mean']:.1f}", f"{s['p90']:.1f}", f"{s['p99']:.1f}", f"{s['max']:.0f}",
                str(s["gt30"]), str(s["gt60"]), f"{s['on_mean']:.1f}/{s['on_max']:.0f}",
                f"{s['off_mean']:.1f}/{s['off_max']:.0f}", cl]
        for (_, x), v in zip(cols, vals):
            dr.text((x, yy), v, fill=(20, 20, 20) if key == "move720" else (60, 60, 60), font=mono)
        yy += 21
    dr.text((30, H - 28), "720 deg/s moving turns; after >=0.2 s at rest the bow snaps to the new course before moving.  Normal travel p90 is ~1 deg; only the departure frame can lag.",
            fill=(70, 70, 70), font=f12)
    img.save(out_path)


def heading_gif(out_path, rows, records, interp, yaws_old, yaws_new, yaw_old_name, yaw_new_name, t0, t1, fps=30.0):
    t_ref = rows[0]["time_ms"]
    t0ms, t1ms = t_ref + t0 * 1000.0, t_ref + t1 * 1000.0
    models = L.run_models(rows, {"ab": lambda: L.Model("ab", a=0.5, b=0.15)})
    ab_root = models["ab"]
    row_times = [r["time_ms"] for r in rows]

    def at(k):
        return ab_root[k][1], ab_root[k][2]

    pts = []
    for kk, r in enumerate(rows):
        if r["hasRoot"] and t0ms <= r["time_ms"] <= t1ms:
            pts.append(interp(r["time_ms"]))
            pts.append((ab_root[kk][1], ab_root[kk][2]))
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    mnx, mxx, mny, mxy = min(xs) - 25, max(xs) + 25, min(ys) - 25, max(ys) + 25
    W, H = 1600, 660
    pw, ph = 765, 530
    f12, f14, f16 = L.font(12), L.font(14), L.font(16)
    imgs = []
    n = int((t1 - t0) * fps)
    for k in range(n + 1):
        tt = t0 + k / fps
        tms = t_ref + tt * 1000.0
        truth = interp(tms)
        speed, phi = actual_travel(interp, tms)
        img = Image.new("RGB", (W, H), (250, 250, 248))
        dr = ImageDraw.Draw(img)
        dr.text((20, 10), "Heading: old corridor-tangent yaw (left) vs new travel-direction yaw (right); same alpha-beta root, flag at stock position",
                fill=(20, 20, 20), font=f16)
        ki = max(0, min(len(rows) - 1, bisect.bisect_right(row_times, tms) - 1))
        for pi, (label, yaws2) in enumerate(((yaw_old_name, yaws_old), (yaw_new_name, yaws_new))):
            x0, y0 = 20 + pi * (pw + 25), 55
            dr.rectangle([x0, y0, x0 + pw, y0 + ph], outline=(180, 180, 180))
            sc = min((pw - 40) / max(1e-6, mxx - mnx), (ph - 40) / max(1e-6, mxy - mny))

            def P(x, y, x0=x0, y0=y0, sc=sc):
                return (x0 + 20 + (x - mnx) * sc, y0 + ph - 20 - (y - mny) * sc)

            trail = []
            for kk, r in enumerate(rows):
                if t0ms <= r["time_ms"] <= tms and r["hasRoot"]:
                    trail.append(interp(r["time_ms"]))
            if len(trail) > 1:
                dr.line([P(*p) for p in trail], fill=(180, 180, 180), width=3)
            mt = []
            for kk, r in enumerate(rows):
                if t0ms <= r["time_ms"] <= tms and r["hasRoot"]:
                    mt.append((ab_root[kk][1], ab_root[kk][2]))
            if len(mt) > 1:
                dr.line([P(*p) for p in mt], fill=(30, 120, 50), width=2)
            root = (ab_root[ki][1], ab_root[ki][2])
            yaw = yaws2[ki] if yaws2[ki] is not None else 0.0
            # travel direction arrow (grey) from the flag
            fx, fy = P(*truth)
            if speed >= MOVING:
                ex, ey = P(truth[0] + math.cos(phi) * 45.0, truth[1] + math.sin(phi) * 45.0)
                dr.line([fx, fy, ex, ey], fill=(120, 120, 120), width=3)
            L.draw_flag(dr, fx, fy)
            poly = L.ship_polygon(root[0], root[1], yaw, P)
            dr.polygon(poly, fill=(205, 225, 245) if pi == 0 else (200, 238, 208), outline=(30, 30, 30))
            rx, ry = P(*root)
            dr.ellipse([rx - 3, ry - 3, rx + 3, ry + 3], fill=(30, 30, 30))
            dev = abs(math.degrees(math.remainder((yaw - math.pi / 2.0) - phi, 2.0 * math.pi))) if speed >= MOVING else 0.0
            dr.text((x0 + 12, y0 + 10), label, fill=(20, 20, 20), font=f14)
            dr.text((x0 + 12, y0 + ph - 44), f"t={tt:.2f}s  travel speed={speed:.0f} u/s  front-travel dev={dev:.0f} deg", fill=(30, 30, 30), font=f12)
            dr.text((x0 + 12, y0 + ph - 26), f"yaw={math.degrees(math.remainder(yaw, 2 * math.pi)):.0f} deg  travel={math.degrees(phi):.0f} deg", fill=(60, 60, 60), font=f12)
        imgs.append(img.convert("P", palette=Image.ADAPTIVE))
    imgs[0].save(out_path, save_all=True, append_images=imgs[1:], duration=int(1000 / fps), loop=0, optimize=False)


def main():
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--trace", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--no-gif", action="store_true")
    args = ap.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    rows = L.load_unit(args.trace)
    records = L.build_records(rows)
    interp = L.make_interp(records)
    yaws = {
        "oldb": old_b_yaw(rows),
        "corridor": corridor_yaw(rows),
        "move360": movement_yaw(rows, 360.0),
        "move540": movement_yaw(rows, 540.0),
        "move720": movement_yaw(rows, 720.0),
        "move900": movement_yaw(rows, 900.0),
    }
    names = {"oldb": "old B (trace outYaw)", "corridor": "corridor yaw-only (e18fd1b7)", "move360": "movement yaw 360",
             "move540": "movement yaw 540", "move720": "movement yaw 720 (snap)", "move900": "movement yaw 900 (snap)"}
    stats = {k: metrics(rows, interp, yaws[k], names[k]) for k in yaws}
    for k in ("oldb", "corridor", "move720"):
        s = stats[k]
        print(f"{s['name']:28s} mean {s['mean']:.1f} p90 {s['p90']:.1f} p99 {s['p99']:.1f} max {s['max']:.0f} "
              f">30 {s['gt30']} >60 {s['gt60']} | on {s['on_mean']:.1f}/{s['on_max']:.0f} off {s['off_mean']:.1f}/{s['off_max']:.0f} "
              f"| clusters {[(round(a,2),round(b,2),round(mx)) for a,b,mx in s['clusters']]}")
    chart(out / "heading_models.png", rows, interp, yaws, stats)
    if not args.no_gif:
        heading_gif(out / "heading_old_vs_new_fast.gif", rows, records, interp, yaws["corridor"], yaws["move720"],
                    "old: corridor tangent yaw (e18fd1b7)", "new: heading follows travel (720 deg/s, snap after rest)", 15.8, 19.2, 30.0)
        heading_gif(out / "heading_old_vs_new_bend.gif", rows, records, interp, yaws["corridor"], yaws["move720"],
                    "old: corridor tangent yaw (e18fd1b7)", "new: heading follows travel (720 deg/s, snap after rest)", 4.4, 8.0, 30.0)


if __name__ == "__main__":
    main()
