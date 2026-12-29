"""Check exposed edges of the 23:42 IGE1 replay against river_alpha_new.dds."""
import argparse
import math
import struct
from collections import Counter
from pathlib import Path

from PIL import Image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("replay", type=Path)
    parser.add_argument("atlas", type=Path)
    args = parser.parse_args()
    atlas = Image.open(args.atlas).convert("RGBA").getchannel("A")
    raw = (args.replay / "river-snapshot-latest.mesh").read_bytes()
    _, vb, ib = struct.unpack_from("<III", raw)
    vertices = list(struct.iter_unpack("<8f", raw[12:12+vb]))
    edges = Counter()
    for tri in struct.iter_unpack("<3I", raw[12+vb:12+vb+ib]):
        edges.update(tuple(sorted(pair)) for pair in zip(tri, tri[1:] + tri[:1]))

    failed = False
    for label, x, y in [("87,51", 1541, 606), ("91,33", 1778, -394)]:
        samples = []
        for (a, b), count in edges.items():
            if count != 1 or math.hypot(vertices[a][0]-x, vertices[a][1]-y) > 23:
                continue
            # TEXCOORD1 begins at byte 20. Sample inside edges too: two
            # transparent endpoints can interpolate across the opaque centre.
            for k in range(17):
                uv = [(vertices[a][j]*(16-k) + vertices[b][j]*k)/16 for j in (5, 6)]
                pixel = tuple(round(max(0, min(1, t))*(n-1)) for t, n in zip(uv, atlas.size))
                samples.append(atlas.getpixel(pixel))
        high = sum(value > 60 for value in samples)
        print(label, "samples", len(samples), "peak", max(samples, default=None), "above 60", high)
        failed |= not samples or high > 0
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
