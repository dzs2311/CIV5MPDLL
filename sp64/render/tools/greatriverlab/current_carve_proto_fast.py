# current_carve_proto_fast.py -- offline vectorised re-implementation of MPDLL's CURRENT
# CarveChannel (BankCarveZ + CoastCarveWeight + floor) on the real 16:37 v72 snapshot,
# next to the ORIGINAL two-pass shape, for the same three views.
import json, os, math
import numpy as np
from PIL import Image, ImageDraw

mod = r"E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 72)\DLL\SP64"
outdir = os.path.join(os.environ.get("TEMP", "."), "gr_carve_proto"); os.makedirs(outdir, exist_ok=True)
snap = json.load(open(os.path.join(mod, "river-snapshot-latest.json")))
st = int(snap["stride"]); SX, SY = int(snap["samplesX"]), int(snap["samplesY"]); cw = (SX + st - 1) // st; ch = (SY + st - 1) // st
th = np.fromfile(os.path.join(mod, "river-snapshot-latest.bin"), dtype="<u2")[:cw * ch].astype(np.float32).reshape(ch, cw)
sx, sy, sz, ox, oy = snap["sx"], snap["sy"], snap["sz"], snap["ox"], snap["oy"]; waterZ = snap["waterZ"]
# constants from srv_greatriver.h
kRibbonHalf = 8.0; kBedHalf = 5.5; kOuter = 18.0; kDepth = 1.0; kFloorLift = 0.66; kUnder = 0.02; kCoastFade = 0.65
bump_world = (0.05 / 3.0) * (65535.0 / 255.0) * sz
FEATHER = 15.0

def smooth(t):
    t = np.clip(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t)

# BuildBankSections (main stems only)
def build_sections(p):
    pts = p["pts"]; n = len(pts)
    X = np.array([q[0] for q in pts]); Y = np.array([q[1] for q in pts]); SC = np.array([q[2] for q in pts]); Z = np.array([q[3] for q in pts])
    cum = np.zeros(n)
    for i in range(1, n): cum[i] = cum[i - 1] + math.hypot(X[i] - X[i - 1], Y[i] - Y[i - 1])
    CX = np.zeros(n); CY = np.zeros(n); S = SC.copy(); FL = np.ones(n); FR = np.ones(n); SZ = Z.copy()
    for i in range(n):
        a = max(0, i - 1); b = min(n - 1, i + 1)
        dx = X[b] - X[a]; dy = Y[b] - Y[a]; L = math.hypot(dx, dy)
        nx, ny = (-dy / L, dx / L) if L > 1e-6 else (0.0, 1.0)
        sc = SC[i]; s = cum[i]; endDist = min(cum[i], cum[-1] - cum[i])
        shift = sc * smooth((endDist - 5.0) / 23.0) * (1.05 * math.sin(s / 6.3) + 0.55 * math.sin(s / 13.7 + 0.8))
        endFade = smooth((endDist - 6.0) / 22.0)
        aL = 0.15 * math.sin(s / 18.5 + 0.7) + 0.08 * math.sin(s / 7.9 + 2.1)
        aR = 0.15 * math.sin(s / 21.3 + 3.4) + 0.08 * math.sin(s / 8.7 + 0.3)
        FL[i] = 1.0 + endFade * max(-0.22, min(0.22, aL)); FR[i] = 1.0 + endFade * max(-0.22, min(0.22, aR))
        CX[i] = X[i] + nx * shift; CY[i] = Y[i] + ny * shift
    return CX, CY, S, FL, FR, SZ

mains = [p for p in snap["paths"] if p.get("prio", 0) == 0]
SEC = [build_sections(p) for p in mains]

def sample_z(xs, ys):
    fx = np.clip((xs + ox) / (sx * st), 0, cw - 1.001); fy = np.clip((ys + oy) / (sy * st), 0, ch - 1.001)
    c0 = np.floor(fx).astype(np.int32); r0 = np.floor(fy).astype(np.int32); fc = fx - c0; fr = fy - r0
    h00 = th[r0, c0]; h10 = th[r0, c0 + 1]; h01 = th[r0 + 1, c0]; h11 = th[r0 + 1, c0 + 1]
    return ((h00 * (1 - fc) + h10 * fc) * (1 - fr) + (h01 * (1 - fc) + h11 * fc) * fr) * sz / 255.0

def bank_carve_z(d, sc, surfaceZ, origZ, floorZ):
    bedHalf = kBedHalf * sc; ribbonHalf = kRibbonHalf * sc; outer = kOuter * sc
    bedZ = surfaceZ - kDepth * (0.4 + 0.6 * sc)
    bedZ = np.maximum(bedZ, floorZ)
    maxBed = surfaceZ - kUnder
    bedZ = np.minimum(bedZ, maxBed)
    out = np.empty_like(d)
    m0 = d <= bedHalf; m1 = (~m0) & (d <= ribbonHalf); m2 = ~(m0 | m1)
    out[m0] = bedZ[m0]
    out[m1] = (bedZ + (surfaceZ - bedZ) * smooth((d - bedHalf) / (ribbonHalf - bedHalf)))[m1]
    out[m2] = (surfaceZ + (origZ - surfaceZ) * smooth((d - ribbonHalf) / (outer - ribbonHalf)))[m2]
    return out

def view(cx, cy, half, N):
    scale = N / (2.0 * half)
    xs = (cx - half) + (np.arange(N, dtype=np.float64) + 0.5) / scale
    ys = (cy - half) + (np.arange(N, dtype=np.float64) + 0.5) / scale
    XX, YY = np.meshgrid(xs, ys)
    old = sample_z(XX, YY)
    cur = old.copy(); orig = old.copy(); wcur = np.zeros((N, N), np.float32)
    # current carve: nearest segment over all mains (use shifted sections)
    best_d2 = np.full((N, N), 1e30); best_seg = {}
    for mi, (CX, CY, S, FL, FR, SZ) in enumerate(SEC):
        n = len(CX)
        for i in range(n - 1):
            ax, ay, bx, by = CX[i], CY[i], CX[i + 1], CY[i + 1]
            pad = kOuter * max(S[i], S[i + 1]) * 1.3 + 3.0
            if max(ax, bx) + pad < cx - half or min(ax, bx) - pad > cx + half or max(ay, by) + pad < cy - half or min(ay, by) - pad > cy + half: continue
            c0 = max(0, int((min(ax, bx) - pad - (cx - half)) * scale)); c1 = min(N - 1, int((max(ax, bx) + pad - (cx - half)) * scale) + 1)
            r0 = max(0, int((min(ay, by) - pad - (cy - half)) * scale)); r1 = min(N - 1, int((max(ay, by) + pad - (cy - half)) * scale) + 1)
            if c1 < c0 or r1 < r0: continue
            px = XX[r0:r1 + 1, c0:c1 + 1]; py = YY[r0:r1 + 1, c0:c1 + 1]
            dx = bx - ax; dy = by - ay; dd = dx * dx + dy * dy
            t = np.clip(((px - ax) * dx + (py - ay) * dy) / max(dd, 1e-12), 0, 1)
            qx = ax + t * dx; qy = ay + t * dy
            d2 = (px - qx) ** 2 + (py - qy) ** 2
            sub = best_d2[r0:r1 + 1, c0:c1 + 1]
            upd = d2 < sub
            if upd.any():
                sub[upd] = d2[upd]
                best_seg[(r0, c0, mi, i)] = (r0, r1, c0, c1, mi, i, upd, t, px, py, qx, qy)
    # recompute for chosen segments: easier second pass using best distance map & nearest arrays
    # store nearest data arrays
    near_t = np.zeros((N, N)); near_mi = np.zeros((N, N), np.int32); near_i = np.zeros((N, N), np.int32); near_lat = np.zeros((N, N))
    best = np.full((N, N), 1e30)
    for mi, (CX, CY, S, FL, FR, SZ) in enumerate(SEC):
        n = len(CX)
        for i in range(n - 1):
            ax, ay, bx, by = CX[i], CY[i], CX[i + 1], CY[i + 1]
            pad = kOuter * max(S[i], S[i + 1]) * 1.3 + 3.0
            if max(ax, bx) + pad < cx - half or min(ax, bx) - pad > cx + half or max(ay, by) + pad < cy - half or min(ay, by) - pad > cy + half: continue
            c0 = max(0, int((min(ax, bx) - pad - (cx - half)) * scale)); c1 = min(N - 1, int((max(ax, bx) + pad - (cx - half)) * scale) + 1)
            r0 = max(0, int((min(ay, by) - pad - (cy - half)) * scale)); r1 = min(N - 1, int((max(ay, by) + pad - (cy - half)) * scale) + 1)
            if c1 < c0 or r1 < r0: continue
            px = XX[r0:r1 + 1, c0:c1 + 1]; py = YY[r0:r1 + 1, c0:c1 + 1]
            dx = bx - ax; dy = by - ay; dd = dx * dx + dy * dy
            t = np.clip(((px - ax) * dx + (py - ay) * dy) / max(dd, 1e-12), 0, 1)
            qx = ax + t * dx; qy = ay + t * dy
            d2 = (px - qx) ** 2 + (py - qy) ** 2
            sub = best[r0:r1 + 1, c0:c1 + 1]; upd = d2 < sub
            if upd.any():
                sub[upd] = d2[upd]
                near_t[r0:r1 + 1, c0:c1 + 1][upd] = t[upd]
                near_mi[r0:r1 + 1, c0:c1 + 1][upd] = mi
                near_i[r0:r1 + 1, c0:c1 + 1][upd] = i
                nx, ny = -dy / max(math.sqrt(dd), 1e-9), dx / max(math.sqrt(dd), 1e-9)
                near_lat[r0:r1 + 1, c0:c1 + 1][upd] = ((px - qx) * nx + (py - qy) * ny)[upd]
    d = np.sqrt(best)
    # current carve per-pixel using nearest segment parameters
    for mi, (CX, CY, S, FL, FR, SZ) in enumerate(SEC):
        mask_m = near_mi == mi
        if not mask_m.any(): continue
        i = near_i; t = near_t
        sc0 = S[i]; sc1 = S[np.minimum(i + 1, len(S) - 1)]; sc = sc0 + (sc1 - sc0) * t
        f0 = np.where(near_lat >= 0, FL[i], FR[i]); f1 = np.where(near_lat >= 0, FL[np.minimum(i + 1, len(S) - 1)], FR[np.minimum(i + 1, len(S) - 1)])
        factor = f0 + (f1 - f0) * t
        sc = sc * factor
        surf = SZ[i] + (SZ[np.minimum(i + 1, len(S) - 1)] - SZ[i]) * t
        origZ = old
        hv = np.clip(np.round(old * 255.0 / sz), 0, 65535)
        floorWorld = np.minimum(waterZ + kFloorLift, surf - kUnder - 0.04)
        floorByte = np.ceil(floorWorld / sz); floorByte = np.where((floorByte > 0) & (floorByte * sz > surf - kUnder), floorByte - 1, floorByte)
        floorU16 = floorByte * 256.0
        drawnZ = np.floor(hv / 256.0) * sz
        weight = smooth((drawnZ - waterZ) / kCoastFade)
        destZ = bank_carve_z(d, sc, surf, origZ, floorByte * sz)
        z = origZ + (destZ - origZ) * weight
        nh = np.floor(z * 255.0 / sz + 0.5)
        nv = np.clip(nh, 0, 65535); nv = np.maximum(nv, floorU16)
        upd = mask_m & (d < kOuter * sc) & (nv < hv)
        cur[upd] = nv[upd] * sz / 255.0
    # original two-pass shape (uniform MPDLL ribbon widths from snapshot scale, as previous prototype)
    new = old.copy(); ws = np.zeros((N, N), np.float32)
    for p in mains:
        pts = p["pts"]; X = np.array([q[0] for q in pts]); Y = np.array([q[1] for q in pts]); SC = np.array([q[2] for q in pts]); Z = np.array([q[3] for q in pts])
        for i in range(len(pts) - 1):
            ax, ay, bx, by = X[i], Y[i], X[i + 1], Y[i + 1]; sc0, sc1 = SC[i], SC[i + 1]; za, zb = Z[i], Z[i + 1]
            pad = 8.0 * max(sc0, sc1) + FEATHER + 3.0
            if max(ax, bx) + pad < cx - half or min(ax, bx) - pad > cx + half or max(ay, by) + pad < cy - half or min(ay, by) - pad > cy + half: continue
            c0 = max(0, int((min(ax, bx) - pad - (cx - half)) * scale)); c1 = min(N - 1, int((max(ax, bx) + pad - (cx - half)) * scale) + 1)
            r0 = max(0, int((min(ay, by) - pad - (cy - half)) * scale)); r1 = min(N - 1, int((max(ay, by) + pad - (cy - half)) * scale) + 1)
            if c1 < c0 or r1 < r0: continue
            px = XX[r0:r1 + 1, c0:c1 + 1]; py = YY[r0:r1 + 1, c0:c1 + 1]
            dx = bx - ax; dy = by - ay; dd = dx * dx + dy * dy
            t = np.clip(((px - ax) * dx + (py - ay) * dy) / max(dd, 1e-12), 0, 1)
            qx = ax + t * dx; qy = ay + t * dy
            L = math.sqrt(dd) if dd > 1e-12 else 1.0; nx, ny = -dy / L, dx / L
            lat = (px - qx) * nx + (py - qy) * ny; ad = np.abs(lat)
            halfw = 8.0 * (sc0 + (sc1 - sc0) * t)
            w = np.where(ad <= halfw, 1.0, 1.0 - (ad - halfw) / FEATHER)
            m = ad <= halfw + FEATHER
            tgt = za + (zb - za) * t
            cand = old[r0:r1 + 1, c0:c1 + 1] * (1 - w) + (tgt - bump_world) * w
            sub = new[r0:r1 + 1, c0:c1 + 1]; wsub = ws[r0:r1 + 1, c0:c1 + 1]; upd = m & (w > wsub)
            sub[upd] = cand[upd]; wsub[upd] = w[upd]
    return old, cur, new

def col(z):
    zmin, zmax = 9.0, 14.0
    t = np.clip((z - zmin) / (zmax - zmin), 0, 1)
    return np.stack([40 + 190 * t, 90 + 110 * t, 80 + 40 * t], axis=-1).astype(np.uint8)

def tile_center(tx, ty):
    hx = tx - (ty >> 1); return hx * 64 + ty * 32 + 32 - ox, ((ty * 64 + 128) * sy) - oy

for (tx, ty) in [(38, 24), (85, 37), (38, 51)]:
    cx, cy = tile_center(tx, ty); N = 620; half = 90
    old, cur, new = view(cx, cy, half, N)
    A = Image.fromarray(col(old), "RGB"); B = Image.fromarray(col(cur), "RGB"); C = Image.fromarray(col(new), "RGB")
    out = Image.new("RGB", (N * 3 + 12, N + 24), (20, 24, 28)); out.paste(A, (0, 24)); out.paste(B, (N + 6, 24)); out.paste(C, (2 * N + 12, 24))
    dr = ImageDraw.Draw(out)
    dr.text((8, 6), "BEFORE snapshot (%.0f,%.0f)" % (cx, cy), fill=(235, 235, 220))
    dr.text((N + 14, 6), "CURRENT CarveChannel (BankCarveZ, depth 1.0)", fill=(235, 235, 220))
    dr.text((2 * N + 20, 6), "ORIGINAL two-pass shape (band=surf-0.86, feather 15)", fill=(235, 235, 220))
    p = os.path.join(outdir, "real_compare_t%d_%d.png" % (tx, ty)); out.save(p)
    print("saved", p, "cur drop mean=%.2f max=%.2f | orig drop mean=%.2f max=%.2f" % (float((old - cur)[cur < old - 0.01].mean()) if (cur < old - 0.01).any() else 0, float((old - cur).max()), float((old - new)[new < old - 0.01].mean()) if (new < old - 0.01).any() else 0, float((old - new).max())))
