# verify_makelists_ref.py -- independent re-implementation of the recovered
# 0x005E4980 MakeLists vertex formulas, checked against the Unicorn run of the
# original exe function (tools/emu_5e4980.py N CURVE FLAG -> %TEMP%/emu_makelists_*.json).
import json, os, sys, math
N = int(sys.argv[1]) if len(sys.argv) > 1 else 8
CURVE = int(sys.argv[2]) if len(sys.argv) > 2 else 0
FLAG = int(sys.argv[3]) if len(sys.argv) > 3 else 0
name = "emu_makelists_out.json" if not (CURVE or FLAG) else ("emu_makelists_%s%s.json" % ("curve" if CURVE else "straight", "_flag" if FLAG else ""))
emu = json.load(open(os.path.join(os.environ["TEMP"], name)))
EV = emu["vertices"]; EI = emu["indices"]

if CURVE:
    left = [(10.0 * i, 15.0 * math.sin(0.5 * i) + 6.0, 12.0) for i in range(N)]
    right = [(10.0 * i, 15.0 * math.sin(0.5 * i) - 6.0, 12.0) for i in range(N)]
else:
    left = [(10.0 * i, 6.0, 12.0) for i in range(N)]
    right = [(10.0 * i, -6.0, 12.0) for i in range(N)]

def spline(pts, t):
    k = int(t); f = t - math.floor(t)
    pp = k
    if k >= N - 2:
        pp = k - 1; f = 1.0
    if k != 0:
        w0 = 0.5 * f * f - f + 0.5; w1 = -f * f + f + 0.5; w2 = 0.5 * f * f
    else:
        w0 = f * f - 2 * f + 1; w1 = -1.5 * f * f + 2 * f; w2 = 0.5 * f * f
    P0, P1, P2 = pts[pp], pts[pp + 1], pts[pp + 2] if pp + 2 < len(pts) else (80.0, pts[-1][1], 12.0)
    return tuple(P0[j] * w0 + P1[j] * w1 + P2[j] * w2 for j in range(3))

HEX_Y = 0.866; OV = (0.0, 0.0, 0.0)
steps = 10 * (N - 2) + 1
verts = []; idx = []
acc = 640.0 if FLAG == 0 else 0.0
prev_mid = None
for k in range(steps):
    s = k * 0.1
    t = (N - 2) - s
    A = spline(left, t); B = spline(right, t)
    # world positions of the two banks (overlay = 0)
    ax = A[0] - OV[0]; ay = A[1] * HEX_Y - OV[1]
    bx = B[0] - OV[0]; by = B[1] * HEX_Y - OV[1]
    mid = ((A[0] + B[0]) * 0.5, (A[1] + B[1]) * 0.5)   # raw (pre-0.866) midpoint, as in the original
    if prev_mid is not None:
        acc += math.hypot(mid[0] - prev_mid[0], mid[1] - prev_mid[1])
    prev_mid = mid
    zraw = A[2]  # heights row (same for both banks)
    z = (zraw - OV[2]) / 255.0 * 0.2
    z += 0.25 + 0.25                      # global [0xc16520]==0, then <10.9 correction
    if FLAG == 0 and s < 1.1:
        z += 0.5
    width = math.sqrt((ax - bx) ** 2 + (ay - by) ** 2 + (z - z) ** 2)
    f = width * 0.05
    vA = (0.5 - 0.5 * f) * 0.8
    vB = ((0.5 + 0.5 * f) * 4.0 + 1.0) * 0.2
    remaining = (N - 2) + 0.0001 - s
    if remaining < 1.0:
        cc = 1.0 - remaining * 0.5
    elif acc * 0.00819672 > 0.5:
        cc = 0.5
    else:
        cc = acc * 0.00819672
    u = acc * 0.01
    verts.append([ax, ay, z, u, vA, cc, 0.0, 0.0])
    verts.append([bx, by, z, u, vB, cc, 1.0, 0.0])
    if k > 0:
        i = 2 * k
        idx += [i - 2, i, i + 1, i - 2, i + 1, i - 1]

print("model vertices=%d indices=%d | emulator vertices=%d indices=%d" % (len(verts), len(idx), len(EV), len(EI)))
worst = 0.0; bad = 0
for i, (m, e) in enumerate(zip(verts, EV)):
    d = max(abs(m[j] - e[j]) for j in range(8))
    if d > 1e-3:
        bad += 1
        if bad <= 8: print("  vertex diff at", i, [round(x, 4) for x in m], [round(x, 4) for x in e])
    worst = max(worst, d)
ibad = sum(1 for a, b in zip(idx, EI) if a != b)
print("vertices mismatches=%d worst=%.5f ; index mismatches=%d" % (bad, worst, ibad))
