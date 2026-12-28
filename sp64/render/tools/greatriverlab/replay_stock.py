"""python replay_stock.py offline_lab.exe river-snapshot-latest.json stock-river-3.txt"""
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

exe, source, stock = map(Path, sys.argv[1:])
data = json.loads(source.read_text())
w, h = data["mapW"], data["mapH"]
# Older captures omit dry non-river plots and the material table.
terrain = data.get("bankTerrain", [(-1, 2, 255)] * (w*h))
plots = [[0, 0, *row] for row in terrain]
assert len(plots) == w*h
for x, y, great, edges, kind, *_ in data["plots"]:
    plots[y*w+x][:2] = great, edges
    plots[y*w+x][3] = kind
vb, ib, meta = bytearray(), bytearray(), {}
for line in stock.read_text().splitlines():
    key, *values = line.split()
    if key == "v":
        vb.extend(struct.pack("<8f", *map(float, values)))
    elif key == "i":
        ib.extend(struct.pack("<I", int(values[0])))
    elif len(values) == 1:
        meta[key] = int(values[0])
assert meta["load"] == data["tag"] and meta["stride"] == 32
assert len(vb) == meta["vb"]*32 and len(ib) == meta["ib"]*4
with tempfile.TemporaryDirectory() as directory:
    case = Path(directory)/"stock.bin"
    with case.open("wb") as out:
        out.write(struct.pack("<7I6f", w,h,data["samplesX"],data["samplesY"],data["wrapX"],
                              len(vb),len(ib),*(data[k] for k in ("sx","sy","sz","ox","oy","waterZ"))))
        for plot in plots:
            out.write(struct.pack("<5i", *plot))
        assert data["stride"] == 2
        out.write(source.with_suffix(".bin").read_bytes())
        out.write(vb)
        out.write(ib)
    for mode in ("0", "1"):
        subprocess.run([exe.resolve(), "--stock", case], env=dict(os.environ,SP_UNIFIED_RIVERS=mode),check=True)
