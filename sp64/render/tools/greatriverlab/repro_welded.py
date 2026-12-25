# Offline reproduction of the RUNTIME welded river mesh on the real snapshot (23:52 run),
# with per-vertex uv1 along-coordinate (u1.x) so the river_alpha_new fade-in can be shown.
import json, os, sys, math
import numpy as np
mod = r"E:\Documents\My Games\Sid Meier's Civilization 5\MODS\(1) CIV5MPDLL (v 71)\DLL\SP64"
outdir = os.path.join(os.environ.get("TEMP", "."), "gr_repro"); os.makedirs(outdir, exist_ok=True)
snap = json.load(open(os.path.join(mod, "river-snapshot-latest.json")))
st = int(snap["stride"]); SX, SY = int(snap["samplesX"]), int(snap["samplesY"]); cw = (SX + st - 1) // st; ch = (SY + st - 1) // st
th = np.fromfile(os.path.join(mod, "river-snapshot-latest.bin"), dtype="<u2")[:cw * ch].astype(np.float32).reshape(ch, cw)
sx, sy, sz, ox, oy = snap["sx"], snap["sy"], snap["sz"], snap["ox"], snap["oy"]; wz = snap["waterZ"]
HW = 8.0
verts = []
for line in open(os.path.join(mod, "stock-river-3.txt")):
    t = line.split()
    if t and t[0] == "v": verts.append(tuple(float(x) for x in t[1:]))
pairs = [(verts[2 * k], verts[2 * k + 1]) for k in range(len(verts) // 2)]
stock = []; cur = []; prev = -1.0
for a, b in pairs:
    u1 = a[5]
    if cur and u1 <= prev - 1e-6: stock.append(cur); cur = []
    cur.append((a, b)); prev = u1
if cur: stock.append(cur)
P = snap["paths"]; mains = [p for p in P if p["prio"] == 0]
def rings_of(pts):
    C = np.array([[q[0], q[1]] for q in pts], np.float64); sc = np.array([q[2] for q in pts]); z = np.array([q[3] for q in pts]); lf = np.array([q[4] for q in pts]); rf = np.array([q[5] for q in pts])
    n = len(C); N = np.zeros((n, 2))
    for i in range(n):
        a = C[max(0, i - 1)]; b = C[min(n - 1, i + 1)]; dx, dy = b[0] - a[0], b[1] - a[1]; L = math.hypot(dx, dy) or 1.0
        N[i] = (-dy / L, dx / L)
    arc = np.concatenate([[0], np.cumsum(np.hypot(np.diff(C[:, 0]), np.diff(C[:, 1])))])
    uvA = 0.48 + (0.72 - 0.48) * (arc / arc[-1])
    u1x = 1.0 - uvA
    L = np.column_stack([C[:, 0] + N[:, 0] * (HW * sc * lf), C[:, 1] + N[:, 1] * (HW * sc * lf), z, u1x, np.ones(n)])
    R = np.column_stack([C[:, 0] - N[:, 0] * (HW * sc * rf), C[:, 1] - N[:, 1] * (HW * sc * rf), z, u1x, np.zeros(n)])
    return C, N, L, R, sc
M = [rings_of(p["pts"]) for p in mains]
plans = {0: (96, 22, 24), 1: (96, 19, 22), 2: (77, 14, 28), 3: (104, 7, 27), 4: (78, 21, 24), 5: (147, 27, 17), 6: (61, 2, 51), 7: (136, 1, 14)}
used = set(); tris = []
def addtri(a, b, c, kind): tris.append(([list(a), list(b), list(c)], kind))
def clamp_u1(v, u=0.5):
    v = v.copy()
    if v[3] < u: v[3] = u
    return v
for mi, (mcut, si, kcut) in plans.items():
    C, N, L, R, sc = M[mi]; S = len(C); used.add(si)
    for i in range(mcut, S - 1):
        addtri(L[i], R[i], R[i + 1], "main"); addtri(L[i], R[i + 1], L[i + 1], "main")
    T = stock[si]
    if np.hypot(T[-1][0][0] - C[0][0], T[-1][0][1] - C[0][1]) < np.hypot(T[0][0][0] - C[0][0], T[0][0][1] - C[0][1]): T = T[::-1]
    TL = np.array([[a[0], a[1], a[2], a[5], a[6]] for a, b in T]); TR = np.array([[b[0], b[1], b[2], b[5], b[6]] for a, b in T])
    P0 = C[mcut]; P1 = 0.5 * (TL[kcut][:2] + TR[kcut][:2]); D = float(np.hypot(P1[0] - P0[0], P1[1] - P0[1]))
    direct = np.linalg.norm(L[mcut][:2] - TL[kcut][:2]) + np.linalg.norm(R[mcut][:2] - TR[kcut][:2]) <= np.linalg.norm(L[mcut][:2] - TR[kcut][:2]) + np.linalg.norm(R[mcut][:2] - TL[kcut][:2])
    if D <= 5.0:
        sLk, sRk = (L[mcut], R[mcut]) if direct else (R[mcut], L[mcut])
    else:
        Nseg = max(1, int(math.ceil(D / 1.65)))
        dM = np.array([C[mcut][0] - C[min(mcut + 1, S - 1)][0], C[mcut][1] - C[min(mcut + 1, S - 1)][1]]); dM /= (np.linalg.norm(dM) or 1)
        up = 0.5 * (TL[min(kcut + 1, len(T) - 1)][:2] + TR[min(kcut + 1, len(T) - 1)][:2]) - P1; dU = up / (np.linalg.norm(up) or 1)
        n0 = np.array([-dM[1], dM[0]])
        if np.dot(n0, L[mcut][:2] - P0) < 0: n0 = -n0
        n1 = np.array([-dU[1], dU[0]])
        if np.dot(n1, n0) < 0: n1 = -n1
        targetL_is_L = np.dot(n1, TL[kcut][:2] - P1) >= 0
        tgtL, tgtR = (TL[kcut], TR[kcut]) if targetL_is_L else (TR[kcut], TL[kcut])
        hL0 = np.linalg.norm(L[mcut][:2] - P0); hR0 = np.linalg.norm(R[mcut][:2] - P0)
        hL1 = np.linalg.norm(tgtL[:2] - P1); hR1 = np.linalg.norm(tgtR[:2] - P1)
        Q0 = P0 + dM * D / 3.0; Q1 = P1 - dU * D / 3.0
        ang0 = math.atan2(n0[1], n0[0]); ang1 = math.atan2(n1[1], n1[0]); da = (ang1 - ang0 + math.pi) % (2 * math.pi) - math.pi
        prevL, prevR = L[mcut], R[mcut]
        for j in range(1, Nseg + 1):
            if j == Nseg:
                curL, curR = tgtL.copy(), tgtR.copy()
                curL[3] = 0.5; curR[3] = 0.5
            else:
                t = j / Nseg; u = 1 - t; ts = t * t * (3 - 2 * t)
                vl = L[mcut] + (tgtL - L[mcut]) * ts; vr = R[mcut] + (tgtR - R[mcut]) * ts
                bx = u**3 * P0[0] + 3 * u * u * t * Q0[0] + 3 * u * t * t * Q1[0] + t**3 * P1[0]
                by = u**3 * P0[1] + 3 * u * u * t * Q0[1] + 3 * u * t * t * Q1[1] + t**3 * P1[1]
                dbx = 3 * u * u * (Q0[0] - P0[0]) + 6 * u * t * (Q1[0] - Q0[0]) + 3 * t * t * (P1[0] - Q1[0])
                dby = 3 * u * u * (Q0[1] - P0[1]) + 6 * u * t * (Q1[1] - Q0[1]) + 3 * t * t * (P1[1] - Q1[1])
                ll = math.hypot(dbx, dby) or 1.0; dbx /= ll; dby /= ll
                nx, ny = -dby, dbx; want = ang0 + da * t
                if math.cos(math.atan2(ny, nx) - want) < 0: nx, ny = -nx, -ny
                hL = hL0 + (hL1 - hL0) * t; hR = hR0 + (hR1 - hR0) * t
                vl[0] = bx + nx * hL; vl[1] = by + ny * hL; vr[0] = bx - nx * hR; vr[1] = by - ny * hR
                def gz(x, y):
                    c = int(round((x + ox) / (sx * st))) % cw; r = max(0, min(ch - 1, int(round((y + oy) / (sy * st)))))
                    return float(th[r, c]) / 255.0 * sz
                for v in (vl, vr):
                    g = gz(v[0], v[1]) + 0.12
                    if v[2] < g: v[2] = g
                curL, curR = vl, vr
            addtri(prevL, prevR, curR, "bridge"); addtri(prevL, curR, curL, "bridge")
            prevL, prevR = curL, curR
    for i in range(kcut, len(T) - 1):
        addtri(TL[i], TL[i + 1], TR[i + 1], "stock"); addtri(TL[i], TR[i + 1], TR[i], "stock")
for si, T in enumerate(stock):
    if si in used: continue
    TL = np.array([[a[0], a[1], a[2], a[5], a[6]] for a, b in T]); TR = np.array([[b[0], b[1], b[2], b[5], b[6]] for a, b in T])
    for i in range(len(T) - 1):
        addtri(TL[i], TL[i + 1], TR[i + 1], "stock"); addtri(TL[i], TR[i + 1], TR[i], "stock")
print("offline welded triangles:", len(tris))
json.dump(tris, open(os.path.join(outdir, "welded_tris.json"), "w"))
# report the translucent (u1<0.5) kept stock vertices near welds
import collections
low = collections.Counter()
for tv, kind in tris:
    if kind != "stock": continue
    for v in tv:
        if v[3] < 0.499: low[(round(v[3], 2))] += 1
print("stock vertices with u1<0.5 (fade-in):", sum(low.values()), "e.g.", sorted(low.items())[:12])
