# verify_profile_ref.py -- independent re-implementation of the recovered 0x0062E3C0 rules,
# checked against the Unicorn run of the ORIGINAL exe function on the same synthetic input
# (tools/emu_62e3c0_dump.py N -> %TEMP%/emu_out.json).
import json, os, sys, math
N = int(sys.argv[1]) if len(sys.argv) > 1 else 8
emu = json.load(open(os.path.join(os.environ["TEMP"], os.environ.get("EMU_JSON", "emu_out.json"))))
EA, EB = emu["A"], emu["B"]

# synthetic rows (same as emu_62e3c0.py)
if os.environ.get("CURVE"):
    center = [(10.0 * i, 15.0 * math.sin(0.5 * i), 12.0) for i in range(N)]
    left = [(10.0 * i, 15.0 * math.sin(0.5 * i) + 6.0, 12.0) for i in range(N)]
    right = [(10.0 * i, 15.0 * math.sin(0.5 * i) - 6.0, 12.0) for i in range(N)]
else:
    center = [(10.0 * i, 0.0, 12.0) for i in range(N)]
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

def deriv(pts, t):
    k = int(t); f = t - math.floor(t)
    pp = k
    if k >= N - 2:
        pp = k - 1; f = 1.0
    if k != 0:
        w0 = f - 1.0; w1 = 1.0 - 2.0 * f; w2 = f
    else:
        w0 = 2.0 * f - 2.0; w1 = 2.0 - 3.0 * f; w2 = f
    P0, P1, P2 = pts[pp], pts[pp + 1], pts[pp + 2] if pp + 2 < len(pts) else (80.0, pts[-1][1], 12.0)
    return tuple(P0[j] * w0 + P1[j] * w1 + P2[j] * w2 for j in range(3))

def norm(v):
    L = math.sqrt(sum(c * c for c in v))
    return tuple(c / L for c in v) if L > 1e-12 else (0.0, 0.0, 0.0)

def rot90(v):  # (x,y,z) -> (-y,x,0) normalized, as in the original
    return norm((-v[1], v[0], 0.0))

A = []; B = []
steps = 10 * (N - 2)
for step in range(1, steps + 1):
    s = step * 0.1; sp = s - 0.1
    Acur = spline(center, s); Bcur = spline(left, s); Ccur = spline(right, s)
    Aprev = spline(center, sp); Bprev = spline(left, sp); Cprev = spline(right, sp)
    R1 = rot90(norm(deriv(center, s))); R2 = rot90(norm(deriv(center, sp)))
    P = tuple(15.0 * c for c in R1); Q = tuple(15.0 * c for c in R2)
    def add(a, b): return tuple(a[i] + b[i] for i in range(3))
    def sub(a, b): return tuple(a[i] - b[i] for i in range(3))
    # list A: 12 vertices (4 triangles)
    A += [(Bprev, 0.0, 1.0), (Bcur, 0.0, 1.0), (Acur, 1.0, 1.0),
          (Bprev, 0.0, 1.0), (Acur, 1.0, 1.0), (Aprev, 1.0, 1.0),
          (Aprev, 1.0, 1.0), (Acur, 1.0, 1.0), (Ccur, 0.0, 1.0),
          (Aprev, 1.0, 1.0), (Ccur, 0.0, 1.0), (Cprev, 0.0, 1.0)]
    # list B: 18 vertices (6 triangles)
    B += [(add(Bprev, Q), 0.0), (add(Bcur, P), 0.0), (Bcur, 1.0),
          (add(Bprev, Q), 0.0), (Bcur, 1.0), (Bprev, 1.0),
          (Bprev, 1.0), (Bcur, 1.0), (Ccur, 1.0),
          (Bprev, 1.0), (Ccur, 1.0), (Cprev, 1.0),
          (Cprev, 1.0), (Ccur, 1.0), (sub(Ccur, P), 0.0),
          (Cprev, 1.0), (sub(Ccur, P), 0.0), (sub(Cprev, Q), 0.0)]

# caps: A end +15 along tangent; B start -30 and end +30 along tangent
def tangent(pts, s):
    d = norm(deriv(pts, s)); return d
t_end = tangent(center, steps * 0.1)
t_start = tangent(center, 0.0)
Aend = A[-12:]; Bstart = B[:18]; Bend = B[-18:]
# ring helper: for A cap use last step's ring (Bprev/Cprev? no: the last sampled ring = prev of step 'steps+1')
last_s = steps * 0.1
A_last = spline(center, last_s); B_last = spline(left, last_s); C_last = spline(right, last_s)
def adv(p, t, d): return tuple(p[i] + t * d[i] for i in range(3))
# A end cap: (B,B',A') (B,A',A) (A,A',C') (A,C',C), new ring w4=0, w3 bank0/center1
Bp = adv(B_last, 15.0, t_end); Ap = adv(A_last, 15.0, t_end); Cp = adv(C_last, 15.0, t_end)
A += [(B_last, 0.0, 1.0), (Bp, 0.0, 0.0), (Ap, 1.0, 0.0),
      (B_last, 0.0, 1.0), (Ap, 1.0, 0.0), (A_last, 1.0, 1.0),
      (A_last, 1.0, 1.0), (Ap, 1.0, 0.0), (Cp, 0.0, 0.0),
      (A_last, 1.0, 1.0), (Cp, 0.0, 0.0), (C_last, 0.0, 1.0)]
# B caps: outer offset ring at a sample: B±15, C±15; here use the same offsets as the main step's R
R1s = rot90(norm(deriv(center, 0.0))); R1e = rot90(norm(deriv(center, last_s)))
P0 = tuple(15.0 * c for c in R1s); Pe = tuple(15.0 * c for c in R1e)
def ring(sample_s, off):  # returns (B, B+off, C, C-off)
    b = spline(left, sample_s); c = spline(right, sample_s)
    return b, add(b, off), c, sub(c, off)
b0, b0o, c0, c0o = ring(0.0, P0)
b1, b1o, c1, c1o = ring(0.0, P0)   # same ring, shifted back by 30 along tangent
def back(p, t, d): return tuple(p[i] - t * d[i] for i in range(3))
bs = (back(b0, 30.0, t_start), back(b0o, 30.0, t_start), back(c0, 30.0, t_start), back(c0o, 30.0, t_start))
def cap18(ring_real, ring_far):
    br, bro, cr, cro = ring_real; bf, bfo, cf, cfo = ring_far
    return [(bro, 0.0), (bfo, 0.0), (bf, 0.0),
            (bro, 0.0), (bf, 0.0), (br, 1.0),
            (br, 1.0), (bf, 0.0), (cf, 0.0),
            (br, 1.0), (cf, 0.0), (cr, 1.0),
            (cr, 1.0), (cf, 0.0), (cfo, 0.0),
            (cr, 1.0), (cfo, 0.0), (cro, 0.0)]
Bstart_model = cap18((b0, b0o, c0, c0o), bs)
be, beo, ce, ceo = ring(last_s, Pe)
bf2 = (adv(be, 30.0, t_end), adv(beo, 30.0, t_end), adv(ce, 30.0, t_end), adv(ceo, 30.0, t_end))
Bend_model = cap18((be, beo, ce, ceo), bf2)
B = B + Bstart_model + Bend_model

print("model counts A=%d B=%d | emulator A=%d B=%d" % (len(A), len(B), len(EA), len(EB)))
def cmp(name, model, emu_v, w3_model=None):
    worst = 0.0; bad = 0
    for i, (m, e) in enumerate(zip(model, emu_v)):
        if len(m) == 2: pos, w4 = m; w3 = 0.0
        else: pos, w3, w4 = m
        d = max(abs(pos[0] - e[0]), abs(pos[1] - e[1]), abs(pos[2] - e[2]), abs(w4 - e[4]))
        if d > 1e-3: bad += 1; worst = max(worst, d)
    print("%s: compared %d vertices, mismatches=%d worst=%.4f" % (name, min(len(model), len(emu_v)), bad, worst))
    if bad:
        for i, (m, e) in enumerate(zip(model, emu_v)):
            if len(m) == 2: pos, w4 = m; w3 = 0.0
            else: pos, w3, w4 = m
            d = max(abs(pos[0] - e[0]), abs(pos[1] - e[1]), abs(pos[2] - e[2]), abs(w4 - e[4]))
            if d > 1e-3 and bad < 20: print("  diff at", i, m, e)
cmp("A", A, EA)
cmp("B", B, EB)
