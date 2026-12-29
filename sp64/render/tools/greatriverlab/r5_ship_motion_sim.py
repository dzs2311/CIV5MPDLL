#!/usr/bin/env python3
"""Offline motion-curve simulator for river ships (R5 stage 5B).

Uses the real corridor dump (stem position/tangent/width/arc length) and the
river plot chain (the stock root path, straight hex-to-hex segments) to compare
the current B arc-length tracking with curvature-limited / heading-smoothed
variants.  Draws the trajectory and the s(t), speed(t), turn-rate(t), lag(t)
curves as a PNG so the motion can be tuned without launching the game.

Usage:
    python r5_ship_motion_sim.py --corridor corridor_dump.json \
        --snapshot river-snapshot-latest.json --out-dir out --speed 128
"""
from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

D2R = math.pi / 180.0


def wrap_pi(a):
    return math.remainder(a, 2 * math.pi)


def font(size):
    for name in ("arial.ttf", "segoeui.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except Exception:
            pass
    return ImageFont.load_default()


# ----------------------------------------------------------------------------- corridor
def load_corridor(path):
    raw = json.load(open(path, encoding="utf-8"))
    paths = []
    for pts in raw:
        # x, y, z, yaw, width, along
        paths.append([tuple(float(v) for v in q) for q in pts])
    return paths


def corridor_at(corr, s):
    """Interpolate position, tangent yaw, width, and curvature at arc length s."""
    if s <= corr[0][5]:
        q = corr[0]
        return q[0], q[1], q[3], q[4], 0.0
    if s >= corr[-1][5]:
        q = corr[-1]
        return q[0], q[1], q[3], q[4], 0.0
    lo, hi = 0, len(corr) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if corr[mid][5] <= s:
            lo = mid
        else:
            hi = mid
    a, b = corr[lo], corr[hi]
    da = b[5] - a[5]
    t = 0.0 if da <= 1e-9 else (s - a[5]) / da
    x = a[0] + (b[0] - a[0]) * t
    y = a[1] + (b[1] - a[1]) * t
    yaw = a[3] + wrap_pi(b[3] - a[3]) * t
    width = a[4] + (b[4] - a[4]) * t
    return x, y, yaw, width, 0.0


def corridor_curvature(corr, half_window=2.0):
    """Smoothed |d(yaw)/ds| at every station (rad per world unit)."""
    n = len(corr)
    yaws = [q[3] for q in corr]
    al = [q[5] for q in corr]
    # unwrap
    uy = [yaws[0]]
    for a in yaws[1:]:
        uy.append(uy[-1] + wrap_pi(a - uy[-1]))
    k = []
    for i in range(n):
        lo = i
        while lo > 0 and al[i] - al[lo] < half_window:
            lo -= 1
        hi = i
        while hi + 1 < n and al[hi] - al[i] < half_window:
            hi += 1
        ds = al[hi] - al[lo]
        k.append(abs(uy[hi] - uy[lo]) / ds if ds > 1e-6 else 0.0)
    # smooth again over a few stations
    ks = []
    for i in range(n):
        lo = max(0, i - 2)
        hi = min(n - 1, i + 2)
        ks.append(sum(k[lo:hi + 1]) / (hi - lo + 1))
    return ks


def curvature_at(corr, ks, s):
    if s <= corr[0][5]:
        return ks[0]
    if s >= corr[-1][5]:
        return ks[-1]
    lo, hi = 0, len(corr) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if corr[mid][5] <= s:
            lo = mid
        else:
            hi = mid
    da = corr[hi][5] - corr[lo][5]
    t = 0.0 if da <= 1e-9 else (s - corr[lo][5]) / da
    return ks[lo] + (ks[hi] - ks[lo]) * t


def chord_yaw(corr, s, half):
    """Heading (placement yaw) of the chord through P(s-half)..P(s+half)."""
    x0, y0, _, _, _ = corridor_at(corr, s - half)
    x1, y1, _, _, _ = corridor_at(corr, s + half)
    if abs(x1 - x0) + abs(y1 - y0) < 1e-6:
        return corridor_at(corr, s)[2]
    return math.atan2(y1 - y0, x1 - x0) + math.pi / 2


def time_warp_table(corr, ks, omega_deg, v_cap, v_min=10.0):
    """T(s): cumulative time along the corridor for the speed profile
    v(s) = clamp(min(v_cap, omega / kappa(s)), v_min, v_cap).  The profile
    slows in bends; T is increasing in s and is inverted for model E."""
    omega = omega_deg * D2R
    T = [0.0]
    for i in range(1, len(corr)):
        ds = corr[i][5] - corr[i - 1][5]
        k = 0.5 * (ks[i] + ks[i - 1])
        v = max(v_min, min(v_cap, omega / max(k, 1e-4)))
        T.append(T[-1] + ds / v)
    return T


def solve_warp_profile(corr, ks, v_stock, omega_deg, straight_factor, s_start, s_end, v_min=8.0):
    """Find a speed profile v(s) = clamp(min(v_cap, omega/kappa(s)), v_min)
    whose time-warped actual speed is `straight_factor * v_stock` on straights
    and whose actual turn rate in bends is `omega_deg`.  Returns (T, scale,
    v_cap, omega_profile); the actual speed is v(s) * scale."""
    omega = omega_deg * D2R
    S = abs(s_end - s_start)
    scale = 1.0
    T = [0.0]
    v_cap = straight_factor * v_stock
    omega_prof = omega
    for _ in range(10):
        v_cap = straight_factor * v_stock / scale
        omega_prof = omega / scale
        T = [0.0]
        for i in range(1, len(corr)):
            ds = corr[i][5] - corr[i - 1][5]
            k = 0.5 * (ks[i] + ks[i - 1])
            v = max(v_min, min(v_cap, omega_prof / max(k, 1e-4)))
            T.append(T[-1] + ds / v)
        t0 = table_at(corr, T, s_start)
        t1 = table_at(corr, T, s_end)
        t_route = abs(t1 - t0)
        v_eff = S / t_route if t_route > 1e-9 else v_stock
        scale = v_stock / v_eff
    return T, scale, v_cap, omega_prof


def solve_route_profile(corr, ks, v_stock, omega_list, straight_max, s_start, s_end):
    """Adaptive time-warp profile for one route.

    Pick the slowest turn-rate target from omega_list for which the straight
    speed needed to arrive together with the stock root stays at or below
    straight_max * v_stock.  If none fits, cap the straight speed and let the
    time-warp scale the profile up (the reported actual turn rate rises).
    """
    S = abs(s_end - s_start)
    T_stock = S / v_stock if v_stock > 1e-9 else 1.0
    n = len(corr)

    def build_T(v_straight, omega):
        T = [0.0]
        for i in range(1, n):
            ds = corr[i][5] - corr[i - 1][5]
            k = 0.5 * (ks[i] + ks[i - 1])
            v = max(1e-3, min(v_straight, omega / max(k, 1e-4)))
            T.append(T[-1] + ds / v)
        return T

    def route_time(T):
        return abs(table_at(corr, T, s_end) - table_at(corr, T, s_start))

    chosen = None
    for om_deg in omega_list:
        omega = om_deg * D2R
        t_bend = route_time(build_T(1e9, omega))
        if t_bend >= T_stock * 0.995:
            continue
        lo, hi = 1.0, 1e6
        for _ in range(40):
            mid = 0.5 * (lo + hi)
            if route_time(build_T(mid, omega)) > T_stock:
                lo = mid
            else:
                hi = mid
        v_straight = 0.5 * (lo + hi)
        if v_straight <= straight_max * v_stock:
            chosen = (om_deg, omega, v_straight)
            break
        if chosen is None or v_straight < chosen[2]:
            chosen = (om_deg, omega, v_straight)
    if chosen is None:
        om_deg = omega_list[-1]
        omega = om_deg * D2R
        v_straight = straight_max * v_stock
        chosen = (om_deg, omega, v_straight)
    om_deg, omega, v_straight = chosen
    T = build_T(v_straight, omega)
    t_route = route_time(T)
    scale = T_stock / t_route if t_route > 1e-9 else 1.0
    return T, om_deg, omega, v_straight, scale, T_stock


def time_to_s(corr, T, t):
    if t <= T[0]:
        return corr[0][5]
    if t >= T[-1]:
        return corr[-1][5]
    lo, hi = 0, len(T) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if T[mid] <= t:
            lo = mid
        else:
            hi = mid
    dt = T[hi] - T[lo]
    u = 0.0 if dt <= 1e-12 else (t - T[lo]) / dt
    return corr[lo][5] + (corr[hi][5] - corr[lo][5]) * u


# ----------------------------------------------------------------------------- stock path
def nearest_on_path(corr, x, y, s_min=-1e30, s_max=1e30):
    best = None
    for i in range(len(corr) - 1):
        a, b = corr[i], corr[i + 1]
        da = b[5] - a[5]
        if da <= 1e-6:
            continue
        t0 = max(0.0, (s_min - a[5]) / da)
        t1 = min(1.0, (s_max - a[5]) / da)
        if t0 > t1:
            continue
        dx, dy = b[0] - a[0], b[1] - a[1]
        l2 = dx * dx + dy * dy
        t = ((x - a[0]) * dx + (y - a[1]) * dy) / l2 if l2 > 1e-12 else 0.0
        t = max(t0, min(t1, t))
        qx, qy = a[0] + dx * t, a[1] + dy * t
        d = math.hypot(x - qx, y - qy)
        if best is None or d < best[0]:
            yaw = a[3] + wrap_pi(b[3] - a[3]) * t
            width = a[4] + (b[4] - a[4]) * t
            best = (d, qx, qy, yaw, width, a[5] + da * t)
    return best


def build_chain(corr, plots, max_dist=30.0):
    out = []
    for x, y in plots:
        best = None
        for i in range(0, len(corr), 4):
            d = math.hypot(x - corr[i][0], y - corr[i][1])
            if best is None or d < best[0]:
                best = (d, i)
        if best[0] < max_dist:
            out.append((best[1], x, y))
    out.sort()
    chain = []
    for _, x, y in out:
        if not chain or abs(chain[-1][0] - x) > 1 or abs(chain[-1][1] - y) > 1:
            chain.append((x, y))
    return chain


def stock_samples(chain, speed, fps):
    dt = 1.0 / fps
    samples = []
    t = 0.0
    for k in range(len(chain) - 1):
        ax, ay = chain[k]
        bx, by = chain[k + 1]
        L = math.hypot(bx - ax, by - ay)
        if L > 80 or L < 10:
            continue
        n = max(2, int(round(L / (speed * dt))))
        for j in range(n):
            u = j / n
            samples.append((t, ax + (bx - ax) * u, ay + (by - ay) * u))
            t += dt
    # final point
    samples.append((t, chain[-1][0], chain[-1][1]))
    return samples, dt


# ----------------------------------------------------------------------------- models
def track_target(corr, samples, dt):
    """Stock root -> arc length on the corridor (current B tracking window)."""
    out = []
    s = None
    prev = None
    for t, x, y in samples:
        step = 0.0 if prev is None else math.hypot(x - prev[0], y - prev[1])
        prev = (x, y)
        if s is None:
            h = nearest_on_path(corr, x, y)
            s = h[5]
        else:
            win = max(16.0, 3.0 * step + 8.0)
            h = nearest_on_path(corr, x, y, s - win, s + win)
            s = h[5]
        out.append((t, x, y, s, h[0], h[3], h[4]))
    return out


def simulate(target, corr, ks, dt, model, omega_max_deg=120.0, catchup=1.5, chord_half=0.0,
             yaw_rate_max_deg=360.0, look=30.0, accel=240.0, nominal=128.0):
    """Simulate one model.  Returns per-frame records."""
    omega_max = omega_max_deg * D2R
    yaw_rate_max = yaw_rate_max_deg * D2R
    s_ship = target[0][3]
    v_ship = 0.0
    yaw_ship = None
    dir_ = 1
    prev_s_target = target[0][3]
    rec = []
    for idx, (t, x, y, s_target, dist, yaw_t, width) in enumerate(target):
        v_stock = 0.0 if idx == 0 else abs(s_target - prev_s_target) / dt
        prev_s_target = s_target
        ds_target = s_target - s_ship
        if model == "B":
            s_ship = s_target
            v_ship = v_stock
        else:
            # curvature over the look-ahead: slow down before a bend, not in it
            kappa = curvature_at(corr, ks, s_ship)
            ss = s_ship + 2.0
            while ss <= s_ship + look:
                kappa = max(kappa, curvature_at(corr, ks, ss))
                ss += 2.0
            v_turn = omega_max / max(kappa, 1e-4)
            v_allow = min(nominal * catchup, v_turn)
            # acceleration / deceleration limit
            if v_ship < v_allow:
                v_ship = min(v_allow, v_ship + accel * dt)
            else:
                v_ship = max(v_allow, v_ship - accel * dt)
            step = max(-v_ship * dt, min(v_ship * dt, ds_target))
            s_ship += step
            v_ship = abs(step) / dt if abs(ds_target) > 1e-9 else 0.0
        # direction along the path from the target's movement (not the smoothed ship)
        ds = s_target - (target[idx - 1][3] if idx > 0 else s_target)
        if abs(ds) > 0.02:
            dir_ = 1 if ds > 0 else -1
        cx, cy, yaw_path, w, _ = corridor_at(corr, s_ship)
        if model == "D" and chord_half > 0:
            yaw_target = chord_yaw(corr, s_ship, chord_half)
        else:
            yaw_target = yaw_path
        if dir_ < 0:
            yaw_target += math.pi
        if yaw_ship is None:
            yaw_ship = yaw_target
        else:
            diff = wrap_pi(yaw_target - yaw_ship)
            mx = yaw_rate_max * dt
            yaw_ship += diff if abs(diff) <= mx else math.copysign(mx, diff)
        # deviation from the local river tangent (bow vs river)
        dev = math.degrees(wrap_pi((yaw_ship - math.pi / 2) - (yaw_path - math.pi / 2)))
        rec.append({
            "t": t, "stock_x": x, "stock_y": y, "ship_x": cx, "ship_y": cy,
            "s_target": s_target, "s": s_ship, "v_stock": v_stock, "v": v_ship,
            "yaw": math.degrees(yaw_ship), "yaw_path": math.degrees(yaw_path),
            "dev": dev, "dist": dist, "width": width,
        })
    # turn rate and position step
    for i, r in enumerate(rec):
        if i == 0:
            r["turn"] = 0.0
            r["step"] = 0.0
        else:
            r["turn"] = math.degrees(wrap_pi((r["yaw"] - rec[i - 1]["yaw"]) * D2R)) / dt
            r["step"] = math.hypot(r["ship_x"] - rec[i - 1]["ship_x"], r["ship_y"] - rec[i - 1]["ship_y"])
    return rec


def table_at(corr, T, s):
    if s <= corr[0][5]:
        return T[0]
    if s >= corr[-1][5]:
        return T[-1]
    lo, hi = 0, len(corr) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if corr[mid][5] <= s:
            lo = mid
        else:
            hi = mid
    da = corr[hi][5] - corr[lo][5]
    t = 0.0 if da <= 1e-9 else (s - corr[lo][5]) / da
    return T[lo] + (T[hi] - T[lo]) * t


def simulate_warp(target, corr, ks, dt, omega_deg=90.0, v_stock=128.0, straight_factor=1.5,
                  chord_half=0.0, yaw_rate_max_deg=360.0):
    """Model E/F: time-warped arc length.

    u = the stock root's normalized progress along the route (0..1); the ship's
    time coordinate along the corridor is T(s_start) + u * (T(s_end)-T(s_start)),
    where T(s) is the integral of 1/v(s) for a curvature-limited speed profile
    v(s) = min(v_cap, omega/kappa(s)).  The ship slows in bends and speeds up on
    straights, and arrives at the destination together with the stock root.
    """
    yaw_rate_max = yaw_rate_max_deg * D2R
    s_start = target[0][3]
    s_end = target[-1][3]
    omega_list = [omega_deg, max(120.0, omega_deg), max(150.0, omega_deg), max(180.0, omega_deg)]
    T, om_chosen, omega_prof, v_straight, scale, T_stock = solve_route_profile(
        corr, ks, v_stock, omega_list, straight_factor, s_start, s_end)
    rec_meta = {"omega_chosen": om_chosen, "omega_actual": om_chosen * scale,
                "v_straight_actual": v_straight * scale, "scale": scale}
    t_start = table_at(corr, T, s_start)
    t_end = table_at(corr, T, s_end)
    yaw_ship = None
    dir_ = 1
    rec = []
    prev_s_target = target[0][3]
    for idx, (t, x, y, s_target, dist, yaw_t, width) in enumerate(target):
        ds_target = s_target - prev_s_target
        prev_s_target = s_target
        if abs(ds_target) > 0.02:
            dir_ = 1 if ds_target > 0 else -1
        if abs(s_end - s_start) < 1e-6:
            u = 1.0
        else:
            u = max(0.0, min(1.0, (s_target - s_start) / (s_end - s_start)))
        Ts = t_start + u * (t_end - t_start)
        s_ship = time_to_s(corr, T, Ts)
        cx, cy, yaw_path, w, _ = corridor_at(corr, s_ship)
        yaw_target = chord_yaw(corr, s_ship, chord_half) if chord_half > 0 else yaw_path
        if dir_ < 0:
            yaw_target += math.pi
        if yaw_ship is None:
            yaw_ship = yaw_target
        else:
            diff = wrap_pi(yaw_target - yaw_ship)
            mx = yaw_rate_max * dt
            yaw_ship += diff if abs(diff) <= mx else math.copysign(mx, diff)
        dev = math.degrees(wrap_pi(yaw_ship - yaw_path))
        rec.append({
            "t": t, "stock_x": x, "stock_y": y, "ship_x": cx, "ship_y": cy,
            "s_target": s_target, "s": s_ship, "v_stock": 0.0 if idx == 0 else abs(ds_target) / dt,
            "v": 0.0, "yaw": math.degrees(yaw_ship), "yaw_path": math.degrees(yaw_path),
            "dev": dev, "dist": dist, "width": width,
        })
    for i, r in enumerate(rec):
        if i == 0:
            r["turn"] = 0.0
            r["step"] = 0.0
            r["v"] = 0.0
        else:
            r["turn"] = math.degrees(wrap_pi((r["yaw"] - rec[i - 1]["yaw"]) * D2R)) / dt
            r["step"] = math.hypot(r["ship_x"] - rec[i - 1]["ship_x"], r["ship_y"] - rec[i - 1]["ship_y"])
            r["v"] = r["step"] / dt
    if rec:
        rec[0]["meta"] = rec_meta
    return rec


# ----------------------------------------------------------------------------- drawing
def add_bow_stern(rec, half_len):
    for r in rec:
        yaw = math.radians(r["yaw"])
        fx, fy = math.sin(yaw), -math.cos(yaw)
        r["bow_x"] = r["ship_x"] + fx * half_len
        r["bow_y"] = r["ship_y"] + fy * half_len
        r["stern_x"] = r["ship_x"] - fx * half_len
        r["stern_y"] = r["ship_y"] - fy * half_len


def zoom_window(corr, records, center_s, half_s):
    pts = [(q[0], q[1]) for q in corr if center_s - half_s <= q[5] <= center_s + half_s]
    for rec in records.values():
        for r in rec:
            if abs(r["s"] - center_s) <= half_s:
                pts += [(r["ship_x"], r["ship_y"]), (r["bow_x"], r["bow_y"]),
                        (r["stern_x"], r["stern_y"])]
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    return min(xs), max(xs), min(ys), max(ys)


def draw_banks(dr, P, corr, s_lo, s_hi):
    left = []
    right = []
    for q in corr:
        if s_lo <= q[5] <= s_hi:
            yaw = q[3]
            nx, ny = math.cos(yaw), math.sin(yaw)
            h = q[4] * 0.5
            left.append(P(q[0] + nx * h, q[1] + ny * h))
            right.append(P(q[0] - nx * h, q[1] - ny * h))
    if len(left) > 1:
        dr.line(left, fill=(150, 200, 235), width=2)
        dr.line(right, fill=(150, 200, 235), width=2)


def draw_ship(dr, P, r, half_len, half_beam, color, filled=False):
    yaw = math.radians(r["yaw"])
    fx, fy = math.sin(yaw), -math.cos(yaw)
    nx, ny = math.cos(yaw), math.sin(yaw)
    cx, cy = r["ship_x"], r["ship_y"]
    corners = []
    for sl, sb in ((1, 1), (1, -1), (-1, -1), (-1, 1)):
        corners.append(P(cx + fx * half_len * sl + nx * half_beam * sb,
                         cy + fy * half_len * sl + ny * half_beam * sb))
    if filled:
        dr.polygon(corners, fill=color)
    else:
        dr.line(corners + [corners[0]], fill=color, width=2)
    bx, by = P(r["bow_x"], r["bow_y"])
    sx, sy = P(r["stern_x"], r["stern_y"])
    dr.ellipse([bx - 4, by - 4, bx + 4, by + 4], fill=(230, 60, 40))
    dr.rectangle([sx - 4, sy - 4, sx + 4, sy + 4], fill=(40, 60, 220))
    mx, my = P(cx, cy)
    dr.ellipse([mx - 2, my - 2, mx + 2, my + 2], fill=(20, 20, 20))


def make_bow_stern_png(out_path, title, corr, chain, records, half_len, center_s, half_s, outline_dt=0.25):
    W, H = 1600, 1000
    img = Image.new("RGB", (W, H), (250, 250, 248))
    dr = ImageDraw.Draw(img)
    f12, f14, f16, f20 = font(12), font(14), font(16), font(20)
    dr.text((20, 12), title, fill=(20, 20, 20), font=f20)
    mnx, mxx, mny, mxy = zoom_window(corr, records, center_s, half_s)
    padx, pady = (mxx - mnx) * 0.12 + half_len + 5, (mxy - mny) * 0.12 + half_len + 5
    mnx -= padx; mxx += padx; mny -= pady; mxy += pady
    colors = {"B": ((220, 40, 40), (245, 140, 40), (150, 40, 200)),
              "E": ((30, 150, 60), (10, 90, 40), (20, 140, 170))}
    titles = {"B": "B current: tangent follows the tight bend (sharp turn)",
              "E": "E adaptive time-warp: slows in the bend, arrives with stock"}
    for pi, key in enumerate(("B", "E")):
        x0, y0, w, h = 30 + pi * 780, 90, 760, 840
        dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
        dr.text((x0 + 10, y0 - 22), titles[key], fill=(20, 20, 20), font=f16)
        sc = min((w - 30) / max(1e-6, mxx - mnx), (h - 30) / max(1e-6, mxy - mny))
        def P(x, y, x0=x0, y0=y0, w=w, h=h, sc=sc):
            return (x0 + 15 + (x - mnx) * sc, y0 + h - 15 - (y - mny) * sc)
        draw_banks(dr, P, corr, center_s - half_s, center_s + half_s)
        dr.line([P(q[0], q[1]) for q in corr if center_s - half_s <= q[5] <= center_s + half_s],
                fill=(110, 160, 210), width=3)
        dr.line([P(x, y) for x, y in chain], fill=(150, 150, 150), width=1)
        for x, y in chain:
            cx, cy = P(x, y)
            dr.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], fill=(110, 110, 110))
        rec = records[key]
        ccol, bcol, scol = colors[key]
        dr.line([P(r["ship_x"], r["ship_y"]) for r in rec], fill=ccol, width=3)
        dr.line([P(r["bow_x"], r["bow_y"]) for r in rec], fill=bcol, width=2)
        dr.line([P(r["stern_x"], r["stern_y"]) for r in rec], fill=scol, width=2)
        # ship outlines every ~0.25 s
        step = max(1, int(round(outline_dt / max(1e-6, rec[1]["t"] - rec[0]["t"]))))
        for i in range(0, len(rec), step):
            draw_ship(dr, P, rec[i], half_len, half_len * 0.42, (80, 80, 80), filled=False)
        lx = x0 + w - 200
        ly = y0 + 10
        for col, lab in ((ccol, "center path"), (bcol, "bow path"), (scol, "stern path")):
            dr.line([lx, ly + 6, lx + 28, ly + 6], fill=col, width=3)
            dr.text((lx + 34, ly), lab, fill=(30, 30, 30), font=f12)
            ly += 18
        dr.ellipse([lx, ly + 2, lx + 8, ly + 10], fill=(230, 60, 40))
        dr.text((lx + 14, ly), "bow dot", fill=(30, 30, 30), font=f12)
        dr.rectangle([lx + 90, ly + 2, lx + 98, ly + 10], fill=(40, 60, 220))
        dr.text((lx + 104, ly), "stern square", fill=(30, 30, 30), font=f12)
    dr.text((30, H - 40), f"ship length {2*half_len:.1f} world units (Trireme hull); "
            f"grey=stock hex path, blue=corridor stem, light blue=water banks; zoom s={center_s:.0f}+/-{half_s:.0f}",
            fill=(90, 90, 90), font=f12)
    img.save(out_path)


def make_bow_stern_gif(out_path, title, corr, chain, records, half_len, center_s, half_s,
                       gif_fps=25.0):
    W, H = 1400, 720
    mnx, mxx, mny, mxy = zoom_window(corr, records, center_s, half_s)
    padx, pady = (mxx - mnx) * 0.12 + half_len + 5, (mxy - mny) * 0.12 + half_len + 5
    mnx -= padx; mxx += padx; mny -= pady; mxy += pady
    colors = {"B": ((220, 40, 40), (245, 140, 40), (150, 40, 200)),
              "E": ((30, 150, 60), (10, 90, 40), (20, 140, 170))}
    titles = {"B": "B current", "E": "E time-warp"}
    recs = {k: records[k] for k in ("B", "E")}
    n = min(len(recs["B"]), len(recs["E"]))
    dt = recs["B"][1]["t"] - recs["B"][0]["t"] if n > 1 else 1 / 60.0
    step = max(1, int(round(1.0 / (dt * gif_fps))))
    frames = []
    f14, f16 = font(14), font(16)
    for fi in range(0, n, step):
        img = Image.new("RGB", (W, H), (250, 250, 248))
        dr = ImageDraw.Draw(img)
        dr.text((20, 10), title, fill=(20, 20, 20), font=f16)
        for pi, key in enumerate(("B", "E")):
            x0, y0, w, h = 20 + pi * 700, 50, 680, 640
            dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
            dr.text((x0 + 10, y0 - 22), titles[key], fill=(20, 20, 20), font=f14)
            sc = min((w - 30) / max(1e-6, mxx - mnx), (h - 30) / max(1e-6, mxy - mny))
            def P(x, y, x0=x0, y0=y0, w=w, h=h, sc=sc):
                return (x0 + 15 + (x - mnx) * sc, y0 + h - 15 - (y - mny) * sc)
            draw_banks(dr, P, corr, center_s - half_s, center_s + half_s)
            dr.line([P(q[0], q[1]) for q in corr if center_s - half_s <= q[5] <= center_s + half_s],
                    fill=(110, 160, 210), width=3)
            dr.line([P(x, y) for x, y in chain], fill=(150, 150, 150), width=1)
            rec = recs[key]
            ccol, bcol, scol = colors[key]
            seg = rec[:fi + 1]
            if len(seg) > 1:
                dr.line([P(r["ship_x"], r["ship_y"]) for r in seg], fill=ccol, width=3)
                dr.line([P(r["bow_x"], r["bow_y"]) for r in seg], fill=bcol, width=2)
                dr.line([P(r["stern_x"], r["stern_y"]) for r in seg], fill=scol, width=2)
            r = rec[fi]
            draw_ship(dr, P, r, half_len, half_len * 0.42, (60, 60, 60), filled=False)
            dr.text((x0 + 12, y0 + h - 24),
                    f"t={r['t']:.2f}s  v={r['v']:.0f} u/s  turn={r['turn']:+.0f} deg/s",
                    fill=(30, 30, 30), font=f14)
        frames.append(img.convert("P", palette=Image.ADAPTIVE))
    frames[0].save(out_path, save_all=True, append_images=frames[1:], duration=int(1000 / gif_fps),
                   loop=0, optimize=False)


def make_chart(out_path, title, corr, chain, records, colors, labels, speed):
    W, H = 1600, 1200
    img = Image.new("RGB", (W, H), (250, 250, 248))
    dr = ImageDraw.Draw(img)
    f12, f14, f16, f20 = font(12), font(14), font(16), font(20)
    dr.text((20, 12), title, fill=(20, 20, 20), font=f20)

    # ---- trajectory panel (top-left)
    px0, py0, pw, ph = 40, 60, 720, 520
    dr.rectangle([px0, py0, px0 + pw, py0 + ph], outline=(180, 180, 180))
    xs = [q[0] for q in corr] + [c[0] for c in chain]
    ys = [q[1] for q in corr] + [c[1] for c in chain]
    mnx, mxx, mny, mxy = min(xs), max(xs), min(ys), max(ys)
    pad = 20.0
    sc = min((pw - 30) / max(1.0, mxx - mnx + 2 * pad), (ph - 30) / max(1.0, mxy - mny + 2 * pad))
    def P(x, y):
        return (px0 + 15 + (x - mnx + pad) * sc, py0 + ph - 15 - (y - mny + pad) * sc)
    # corridor
    dr.line([P(q[0], q[1]) for q in corr], fill=(120, 170, 220), width=3)
    # stock chain
    dr.line([P(x, y) for x, y in chain], fill=(160, 160, 160), width=1)
    for x, y in chain:
        cx, cy = P(x, y)
        dr.ellipse([cx - 3, cy - 3, cx + 3, cy + 3], fill=(120, 120, 120))
    # ship trajectories
    for key, col, lab in zip(("B", "E"), colors, labels):
        if key not in records:
            continue
        pts = [P(r["ship_x"], r["ship_y"]) for r in records[key]]
        if len(pts) > 1:
            dr.line(pts, fill=col, width=2)
        # arrows every ~0.5 s
        n = len(records[key])
        for i in range(0, n, max(1, int(0.5 / max(1e-6, records[key][1]["t"] - records[key][0]["t"])))):
            r = records[key][i]
            cx, cy = P(r["ship_x"], r["ship_y"])
            yaw = math.radians(r["yaw"])
            bx, by = math.sin(yaw), -math.cos(yaw)
            dr.line([cx, cy, cx + bx * 10, cy - by * 10], fill=col, width=2)
    # legend
    ly = py0 + 10
    for key, col, lab in zip(("B", "E"), colors, labels):
        if key in records:
            dr.line([px0 + 12, ly + 6, px0 + 34, ly + 6], fill=col, width=3)
            dr.text((px0 + 40, ly), lab, fill=(30, 30, 30), font=f12)
            ly += 18
    dr.text((px0 + 12, py0 + ph - 20), "grey: stock hex path | blue: corridor stem | arrows: heading", fill=(90, 90, 90), font=f12)

    # ---- time series panels
    panels = [
        (800, 60, 760, 250, "speed (world units/s)", lambda r: r["v"], [(60, 60, 60), "stock"]),
        (800, 340, 760, 250, "turn rate (deg/s)", lambda r: r["turn"], None),
        (800, 620, 760, 250, "arc-length lag: s_target - s_ship (world units)", lambda r: r["s_target"] - r["s"], None),
        (800, 900, 760, 240, "heading deviation from river tangent (deg)", lambda r: r["dev"], None),
    ]
    tmax = max(r["t"] for r in records["B"])
    for pi, (x0, y0, w, h, ylab, fn, _) in enumerate(panels):
        dr.rectangle([x0, y0, x0 + w, y0 + h], outline=(180, 180, 180))
        dr.text((x0 + 8, y0 - 20), ylab, fill=(20, 20, 20), font=f14)
        vals = []
        for key in ("B", "E"):
            if key in records:
                vals += [fn(r) for r in records[key]]
        if pi == 0:
            vals += [r["v_stock"] for r in records["B"]]
        if pi == 1:
            vals += [-v for v in vals]
        vmin, vmax = min(vals), max(vals)
        if vmax - vmin < 1e-6:
            vmax = vmin + 1
        dr.text((x0 + 8, y0 + 6), f"{vmax:.0f}", fill=(110, 110, 110), font=f12)
        dr.text((x0 + 8, y0 + h - 20), f"{vmin:.0f}", fill=(110, 110, 110), font=f12)
        def T(t, v):
            return (x0 + 40 + (t / tmax) * (w - 50), y0 + h - 20 - ((v - vmin) / (vmax - vmin)) * (h - 40))
        # zero line
        if vmin < 0 < vmax:
            _, zy = T(0, 0)
            dr.line([x0 + 40, zy, x0 + w - 10, zy], fill=(210, 210, 210), width=1)
        if pi == 0:
            dr.line([T(r["t"], r["v_stock"]) for r in records["B"]], fill=(170, 170, 170), width=2)
        for key, col in zip(("B", "E"), colors):
            if key in records:
                dr.line([T(r["t"], fn(r)) for r in records[key]], fill=col, width=2)
        dr.text((x0 + w - 70, y0 + h - 20), f"t={tmax:.1f}s", fill=(110, 110, 110), font=f12)

    img.save(out_path)


def summary(records, name):
    rec = records[name]
    turns = [abs(r["turn"]) for r in rec]
    devs = [abs(r["dev"]) for r in rec]
    steps = [r["step"] for r in rec]
    lags = [r["s_target"] - r["s"] for r in rec]
    out = {
        "max_turn_deg_s": round(max(turns), 1),
        "mean_turn_deg_s": round(sum(turns) / len(turns), 1),
        "max_dev_deg": round(max(devs), 1),
        "max_step_units": round(max(steps), 2),
        "max_speed": round(max(r["v"] for r in rec), 1),
        "final_lag": round(lags[-1], 2),
        "max_lag": round(max(lags), 2),
        "max_abs_lag": round(max(abs(v) for v in lags), 2),
    }
    if "meta" in rec[0]:
        m = rec[0]["meta"]
        out["omega_chosen"] = m["omega_chosen"]
        out["omega_actual"] = round(m["omega_actual"], 1)
        out["v_straight_actual"] = round(m["v_straight_actual"], 1)
        out["scale"] = round(m["scale"], 3)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--corridor", required=True)
    ap.add_argument("--snapshot", required=True)
    ap.add_argument("--out-dir", required=True)
    ap.add_argument("--path", type=int, default=1)
    ap.add_argument("--speed", type=float, default=128.0, help="stock root speed, world units/s")
    ap.add_argument("--fps", type=float, default=60.0)
    ap.add_argument("--omega", type=float, default=120.0, help="C/D max turn rate, deg/s")
    ap.add_argument("--catchup", type=float, default=1.5)
    ap.add_argument("--chord", type=float, default=12.0, help="D chord half-window, world units")
    ap.add_argument("--look", type=float, default=30.0, help="C/D curvature look-ahead, world units")
    ap.add_argument("--accel", type=float, default=240.0, help="C/D speed acceleration limit, units/s^2")
    ap.add_argument("--vcap", type=float, default=150.0, help="E/F profile straight speed, units/s")
    ap.add_argument("--straight", type=float, default=1.5, help="E/F actual straight speed / stock speed")
    ap.add_argument("--yaw-rate", type=float, default=360.0, help="max ship yaw rate, deg/s")
    ap.add_argument("--ship-length", type=float, default=26.85, help="ship length for bow/stern trails, world units")
    ap.add_argument("--zoom-half", type=float, default=90.0, help="bow/stern image/GIF zoom half-range, world units")
    ap.add_argument("--full-route", action="store_true", help="show the whole route instead of one bend")
    ap.add_argument("--gif-fps", type=float, default=25.0)
    ap.add_argument("--no-gif", action="store_true")
    ap.add_argument("--all-paths", action="store_true")
    args = ap.parse_args()
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)
    corrs = load_corridor(args.corridor)
    snap = json.load(open(args.snapshot, encoding="utf-8"))
    plots = [(q[5], q[6]) for q in snap["plots"] if q[2]]
    paths = range(len(corrs)) if args.all_paths else [args.path]
    all_sum = {}
    for pi in paths:
        corr = corrs[pi]
        ks = corridor_curvature(corr)
        chain = build_chain(corr, plots)
        samples, dt = stock_samples(chain, args.speed, args.fps)
        target = track_target(corr, samples, dt)
        recs = {}
        recs["B"] = simulate(target, corr, ks, dt, "B", yaw_rate_max_deg=args.yaw_rate)
        recs["E"] = simulate_warp(target, corr, ks, dt, omega_deg=args.omega, v_stock=args.speed,
                                  straight_factor=args.straight, chord_half=0.0, yaw_rate_max_deg=args.yaw_rate)
        half_len = args.ship_length * 0.5
        for k in ("B", "E"):
            add_bow_stern(recs[k], half_len)
        s0, s1 = target[0][3], target[-1][3]
        lo_s, hi_s = min(s0, s1), max(s0, s1)
        cand = [(ks[i], corr[i][5]) for i in range(len(corr)) if lo_s - 10 <= corr[i][5] <= hi_s + 10]
        center_s = max(cand)[1] if cand else 0.5 * (lo_s + hi_s)
        if args.full_route:
            center_s = 0.5 * (lo_s + hi_s)
            half_s = 0.5 * (hi_s - lo_s) + 20.0
            outline_dt = 0.35
        else:
            half_s = args.zoom_half
            outline_dt = 0.25
        colors = [(220, 50, 50), (30, 140, 60)]
        labels = ["B current (arc length, tangent)",
                  f"E adaptive time-warp (omega>={args.omega:.0f} deg/s, straight<={args.straight:.2f}x)"]
        title = f"path {pi} | stock speed {args.speed:.0f} u/s | fps {args.fps:.0f} | length {corr[-1][5]:.0f}"
        make_chart(out / f"motion_path{pi}_speed{int(args.speed)}.png", title, corr, chain, recs, colors, labels, args.speed)
        make_bow_stern_png(out / f"motion_path{pi}_bow_stern.png", title, corr, chain, recs, half_len,
                           center_s, half_s, outline_dt=outline_dt)
        if not args.no_gif:
            make_bow_stern_gif(out / f"motion_path{pi}_bow_stern.gif", title, corr, chain, recs, half_len,
                               center_s, half_s, gif_fps=args.gif_fps)
        s = {"speed": args.speed, "fps": args.fps, "omega": args.omega, "catchup": args.catchup,
             "vcap": args.vcap, "straight": args.straight,
             "chord": args.chord, "look": args.look, "accel": args.accel,
             "yaw_rate_max": args.yaw_rate, "chain": chain}
        for k in ("B", "E"):
            s[k] = summary(recs, k)
        all_sum[f"path{pi}"] = s
        print(f"=== path {pi} (speed {args.speed:.0f}, fps {args.fps:.0f})")
        for k in ("B", "E"):
            print(" ", k, s[k])
    json.dump(all_sum, open(out / f"motion_summary_speed{int(args.speed)}.json", "w", encoding="utf-8"),
              ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
