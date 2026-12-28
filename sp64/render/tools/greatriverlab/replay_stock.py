"""Replay a captured stock river mesh through the offline lab.

Usage:
    python replay_stock.py offline_lab.exe river-snapshot-latest.json stock-river-3.txt
    python replay_stock.py ... --out-dir BuildTemp/R4-runs/<run>/runs/A --modes 0,1

Without --out-dir the historical behaviour is kept: both modes run in the
current directory and the unified mode (1) leaves the final snapshot files.
With --out-dir each mode runs in its own directory with stdout/stderr saved
to replay-mode<N>.log, so the two snapshots can be compared afterwards.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("exe")
parser.add_argument("source")
parser.add_argument("stock")
parser.add_argument("--out-dir")
parser.add_argument("--modes", default="0,1")
args = parser.parse_args()

exe, source, stock = map(Path, (args.exe, args.source, args.stock))
modes = [m.strip() for m in args.modes.split(",") if m.strip()]
out_dir = Path(args.out_dir) if args.out_dir else None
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
mat_path = source.with_suffix(".mat")
mat = mat_path.read_bytes() if mat_path.exists() else b""
if mat:
    expected_mat = (data["samplesX"] // 2) * (data["samplesY"] // 2)
    if len(mat) != expected_mat:
        raise ValueError("material snapshot size mismatch: %d != %d" % (len(mat), expected_mat))
with tempfile.TemporaryDirectory() as directory:
    case = Path(directory)/"stock.bin"
    with case.open("wb") as out:
        out.write(struct.pack("<8I6f", w,h,data["samplesX"],data["samplesY"],data["wrapX"],
                              len(vb),len(ib),len(mat),*(data[k] for k in ("sx","sy","sz","ox","oy","waterZ"))))
        for plot in plots:
            out.write(struct.pack("<5i", *plot))
        assert data["stride"] == 2
        out.write(source.with_suffix(".bin").read_bytes())
        out.write(mat)
        out.write(vb)
        out.write(ib)
    for mode in modes:
        env = dict(os.environ, SP_UNIFIED_RIVERS=mode)
        if out_dir is None:
            subprocess.run([exe.resolve(), "--stock", case], env=env, check=True)
            continue
        mode_dir = out_dir / ("mode" + mode)
        mode_dir.mkdir(parents=True, exist_ok=True)
        # WriteRiverSnapshot uses GetModuleFileNameW(NULL): run a copy of the
        # lab inside each mode directory so the two modes cannot overwrite
        # each other's river-snapshot-latest.* files.
        mode_exe = mode_dir / exe.name
        if mode_exe.resolve() != exe.resolve():
            shutil.copy2(exe.resolve(), mode_exe)
        log = mode_dir / ("replay-mode" + mode + ".log")
        with log.open("w", encoding="utf-8") as f:
            f.write("command: %s --stock %s\n" % (mode_exe, case))
            f.write("SP_UNIFIED_RIVERS=%s\n" % mode)
            f.flush()
            done = subprocess.run([mode_exe, "--stock", case], cwd=mode_dir,
                                  env=env, stdout=f, stderr=subprocess.STDOUT)
        if done.returncode:
            raise SystemExit("replay mode %s failed with exit code %d" % (mode, done.returncode))
