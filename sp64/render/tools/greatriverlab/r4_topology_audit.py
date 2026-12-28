"""Audit Great River chains in a snapshot against the generation conventions:
upstream stock thin river, length, single continuous stem (no tributary joins),
and a large-enough receiving water body at the mouth.

Usage: python r4_topology_audit.py SNAPSHOT.json [--out report.json]
"""
import argparse
import json
import math
import sys
from collections import deque

# Directions in the order used by the renderer: E, NE, NW, W, SW, SE.
DIRS = [(1, 0), (0, -1), (-1, -1), (-1, 0), (-1, 1), (0, 1)]


def neighbours(x, y, w, h, wrap):
    """Neighbours in E, NE, NW, W, SW, SE order (odd rows shifted +32)."""
    out = []
    for k, (dx, dy) in enumerate(DIRS):
        ny = y + dy
        if k in (1, 2):          # NE / NW
            nx = x + dx + (1 if (y & 1) else 0)
        elif k in (4, 5):        # SW / SE
            nx = x + dx + (1 if (y & 1) else 0)
        else:
            nx = x + dx
        if ny < 0 or ny >= h:
            out.append(None)
            continue
        if wrap:
            nx %= w
        if nx < 0 or nx >= w:
            out.append(None)
            continue
        out.append((nx, ny))
    return out


def edge_river(plots, a, b, w, h, wrap):
    """True when the stock thin-river edge between adjacent plots a and b is live."""
    if a is None or b is None:
        return False
    pa = plots.get(a)
    pb = plots.get(b)
    nb = neighbours(a[0], a[1], w, h, wrap)
    try:
        k = nb.index(b)
    except ValueError:
        return False
    if k == 0:                   # b is E of a: a's W bit (bit0)
        return pa is not None and bool(pa[3] & 1)
    if k == 2:                   # b is NW of a: b's NW bit (bit1)
        return pb is not None and bool(pb[3] & 2)
    if k == 1:                   # b is NE of a: b's NE bit (bit2)
        return pb is not None and bool(pb[3] & 4)
    if k == 3:                   # b is W of a: b's W bit (bit0)
        return pb is not None and bool(pb[3] & 1)
    if k == 4:                   # b is SW of a: a's NE bit (bit2)
        return pa is not None and bool(pa[3] & 4)
    if k == 5:                   # b is SE of a: a's NW bit (bit1)
        return pa is not None and bool(pa[3] & 2)
    return False


def corner_edges(plots, p, w, h, wrap):
    """Live radial thin-river edges at the six corners of plot p."""
    nb = neighbours(p[0], p[1], w, h, wrap)
    corners = [(0, 1), (1,2), (2, 3), (3, 4), (4, 5), (5, 0)]
    out = []
    for k, (i, j) in enumerate(corners):
        out.append(edge_river(plots, nb[i], nb[j], w, h, wrap))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("snapshot")
    ap.add_argument("--out")
    a = ap.parse_args()
    d = json.load(open(a.snapshot, encoding="utf-8"))
    w, h = d["mapW"], d["mapH"]
    wrap = bool(d.get("wrapX", 1))
    plots = {(p[0], p[1]): p for p in d["plots"]}
    great = {k for k, p in plots.items() if p[2] == 1}
    water = {k for k, p in plots.items() if p[4] == 3}
    # connected water bodies
    water_body = {}
    sizes = {}
    for start in water:
        if start in water_body:
            continue
        q = deque([start])
        water_body[start] = start
        comp = [start]
        while q:
            cur = q.popleft()
            for n in neighbours(cur[0], cur[1], w, h, wrap):
                if n in water and n not in water_body:
                    water_body[n] = start
                    comp.append(n)
                    q.append(n)
        sizes[start] = len(comp)
    # Great River components (chains)
    seen = set()
    chains = []
    for start in sorted(great):
        if start in seen:
            continue
        q = deque([start])
        seen.add(start)
        comp = []
        while q:
            cur = q.popleft()
            comp.append(cur)
            for n in neighbours(cur[0], cur[1], w, h, wrap):
                if n in great and n not in seen:
                    seen.add(n)
                    q.append(n)
        chains.append(sorted(comp))

    def order_chain(comp):
        adj = {p: [n for n in neighbours(p[0], p[1], w, h, wrap) if n in comp] for p in comp}
        degs = {p: len(v) for p, v in adj.items()}
        ends = [p for p in comp if degs[p] == 1]
        if not ends:
            return comp, adj, degs, []
        cur = ends[0]
        prev = None
        order = [cur]
        while True:
            nxt = [n for n in adj[cur] if n != prev]
            if not nxt:
                break
            prev, cur = cur, nxt[0]
            order.append(cur)
        return order, adj, degs, ends

    def world(p):
        return plots[p][5], plots[p][6]

    report = {"snapshot": a.snapshot, "great_tiles": len(great), "water_bodies": len(sizes),
              "chains": []}
    for comp in chains:
        order, adj, degs, ends = order_chain(comp)
        length = sum(math.dist(world(order[i]), world(order[i + 1])) for i in range(len(order) - 1))
        junctions = [p for p in comp if degs[p] >= 3]
        # endpoints: mouth = endpoint touching water; upstream = the other endpoint
        mouth = None
        upstream = None
        mouth_bodies = []
        for p in ends:
            nb = neighbours(p[0], p[1], w, h, wrap)
            ws = sorted({water_body[n] for n in nb if n in water})
            if ws:
                if mouth is None:
                    mouth = p
                    mouth_bodies = ws
            elif upstream is None:
                upstream = p
        if len(ends) == 1:
            upstream = ends[0]
        if mouth is None and len(ends) >= 2:
            # no endpoint directly touches water: use the endpoint nearest water
            best = None
            for p in ends:
                nb = neighbours(p[0], p[1], w, h, wrap)
                dist = min([math.dist(world(p), world(n)) for n in nb if n in water] or [1e9])
                if best is None or dist < best[0]:
                    best = (dist, p)
            mouth = best[1] if best and best[0] < 1e9 else None
        up_radial = corner_edges(plots, upstream, w, h, wrap) if upstream else []
        interior_radial = 0
        interior_edge = 0
        for p in comp:
            if p in (upstream, mouth):
                continue
            interior_radial += sum(corner_edges(plots, p, w, h, wrap))
            nb = neighbours(p[0], p[1], w, h, wrap)
            interior_edge += sum(1 for n in nb if n is not None and edge_river(plots, p, n, w, h, wrap))
        edge_adj = 0
        for p in comp:
            nb = neighbours(p[0], p[1], w, h, wrap)
            edge_adj += sum(1 for n in nb if n is not None and edge_river(plots, p, n, w, h, wrap))
        body_sizes = [sizes[b] for b in mouth_bodies]
        entry = {
            "tiles": len(comp),
            "length_world": round(length, 1),
            "degree_hist": {str(k): list(degs.values()).count(k) for k in sorted(set(degs.values()))},
            "junctions": len(junctions),
            "mouth": list(mouth) if mouth else None,
            "mouth_water_sizes": body_sizes,
            "upstream": list(upstream) if upstream else None,
            "upstream_corner_rivers": sum(up_radial),
            "upstream_corners": up_radial,
            "interior_corner_rivers": interior_radial,
            "interior_edge_rivers": interior_edge,
            "chain_edge_adjacent_rivers": edge_adj,
            "endpoints": [list(p) for p in ends],
        }
        report["chains"].append(entry)
    report["chains"].sort(key=lambda c: -c["tiles"])
    # summary
    n = len(report["chains"])
    report["summary"] = {
        "chains": n,
        "total_great_tiles": sum(c["tiles"] for c in report["chains"]),
        "min_tiles": min([c["tiles"] for c in report["chains"]] or [0]),
        "max_tiles": max([c["tiles"] for c in report["chains"]] or [0]),
        "chains_with_junction": sum(1 for c in report["chains"] if c["junctions"]),
        "chains_with_upstream_river": sum(1 for c in report["chains"] if c["upstream_corner_rivers"] > 0),
        "chains_without_upstream_river": [c["upstream"] for c in report["chains"] if c["upstream_corner_rivers"] == 0],
        "chains_with_interior_corner_rivers": sum(1 for c in report["chains"] if c["interior_corner_rivers"]),
        "chains_with_chain_edge_rivers": sum(1 for c in report["chains"] if c["chain_edge_adjacent_rivers"]),
        "mouth_water_sizes": sorted([s for c in report["chains"] for s in c["mouth_water_sizes"]]),
        "chains_without_mouth": sum(1 for c in report["chains"] if not c["mouth_water_sizes"]),
    }
    text = json.dumps(report, ensure_ascii=False, indent=2)
    if a.out:
        open(a.out, "w", encoding="utf-8").write(text)
    print(json.dumps(report["summary"], ensure_ascii=False))
    for c in report["chains"]:
        print(f"  tiles={c['tiles']:2d} len={c['length_world']:7.1f} deg={c['degree_hist']} "
              f"junc={c['junctions']} mouth={c['mouth']} water={c['mouth_water_sizes']} "
              f"up={c['upstream']} up_corner_rivers={c['upstream_corner_rivers']} "
              f"interior_corner={c['interior_corner_rivers']} interior_edge={c['interior_edge_rivers']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
