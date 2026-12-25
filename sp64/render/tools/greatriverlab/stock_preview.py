# Offline wireframe view of the ORIGINAL stock thin-river mesh (the tap dump).
# usage: stock_preview.py <stock-river.txt> <out.png> [strip_index] [margin_world]
import os, sys, math
from PIL import Image, ImageDraw

src = sys.argv[1]
out = sys.argv[2]
want = int(sys.argv[3]) if len(sys.argv) > 3 else 0
margin = float(sys.argv[4]) if len(sys.argv) > 4 else 45.0
verts = []; idxs = []; hdr = {}; draw = None
for line in open(src):
    t = line.split()
    if not t: continue
    if t[0] == "v": verts.append(tuple(float(x) for x in t[1:]))
    elif t[0] == "i": idxs.append(int(t[1]))
    elif t[0] == "draw": draw = [int(x) for x in t[1:]]
    else: hdr[t[0]] = t[1]
topo, start, count, basev, vbo, pas = draw
start += 0
# strips: stations are pairs, u1 restarts (decreases) at each new strip
pairs = [(verts[2 * k], verts[2 * k + 1]) for k in range(len(verts) // 2)]
strips = []; cur = []; prev = -1
for a, b in pairs:
    u1 = a[5]
    if cur and u1 <= prev - 1e-6:
        strips.append(cur); cur = []
    cur.append((a, b)); prev = u1
if cur: strips.append(cur)
st = strips[want]
# triangles referencing stations of this strip
base_station = sum(len(s) for s in strips[:want])
tri = []
for i in range(0, count, 3):
    a, b, c = idxs[i] + basev, idxs[i + 1] + basev, idxs[i + 2] + basev
    if all(base_station * 2 <= q < (base_station + len(st)) * 2 for q in (a, b, c)):
        tri.append((a, b, c))
xs = [v[0] for pair in st for v in pair]; ys = [v[1] for pair in st for v in pair]
cx = 0.5 * (min(xs) + max(xs)); cy = 0.5 * (min(ys) + max(ys))
half = 0.5 * max(max(xs) - min(xs), max(ys) - min(ys)) + margin
scale = 900.0 / (2 * half)
N = 900
def p(q):
    v = verts[q]
    return ((v[0] - (cx - half)) * scale, (v[1] - (cy - half)) * scale)
img = Image.new("RGBA", (N, N), (226, 222, 200, 255))
d = ImageDraw.Draw(img)
# terrain-ish paper background: light grass
img.paste((150, 162, 112, 255), (0, 0, N, N))
over = Image.new("RGBA", (N, N), (0, 0, 0, 0)); od = ImageDraw.Draw(over)
for a, b, c in tri:
    od.polygon([p(a), p(b), p(c)], fill=(96, 158, 204, 190))
img = Image.alpha_composite(img, over)
d = ImageDraw.Draw(img)
# station cross-section lines (the two vertices of each station) in soft colour, triangle edges thin
for a, b in st:
    d.line([p(2 * 0 + 0), p(0)], fill=None) if False else None
edges = set()
for a, b, c in tri:
    for u, v in ((a, b), (b, c), (c, a)):
        edges.add((min(u, v), max(u, v)))
for u, v in edges:
    d.line([p(u), p(v)], fill=(40, 70, 90), width=1)
# cross-section bars at each station: pair (2k,2k+1)
base = base_station * 2
for k in range(len(st)):
    a, b = base + 2 * k, base + 2 * k + 1
    d.line([p(a), p(b)], fill=(250, 215, 90), width=1)
cs = [((a[0] + b[0]) / 2, (a[1] + b[1]) / 2) for a, b in st]
L = sum(math.hypot(cs[k + 1][0] - cs[k][0], cs[k + 1][1] - cs[k][1]) for k in range(len(cs) - 1))
d.rectangle([0, 0, N, 40], fill=(20, 24, 28, 230))
d.text((8, 4), "ORIGINAL stock-river dump (tap mesh), strip %d: %d stations, %d tris, %.1f world units, spacing %.2f" % (want, len(st), len(tri), L, L / max(1, len(st) - 1)), fill=(235, 235, 220))
d.text((8, 20), "blue = stock triangles, dark = triangle edges, yellow = station cross-sections (2 vertices per station)", fill=(220, 225, 235))
img.convert("RGB").save(out)
print("saved", out, "strip", want, "stations", len(st), "tris", len(tri), "spacing", round(L / max(1, len(st) - 1), 2))
