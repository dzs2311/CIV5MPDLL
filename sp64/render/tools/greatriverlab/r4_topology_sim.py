"""Run the SuperPower Great River topology simulator against the generator
function currently installed in AssignStartingPlots.lua.

The simulator builds a synthetic stock river map (ocean outlet, sourceless
system, one-tile pond, 27-tile lake) and asserts the conventions: one
continuous stem, exactly one large-water mouth, a surviving stock thin river
at the upstream endpoint, no sourceless/pond chains.

Usage: python r4_topology_sim.py [--assign PATH] [--simulate PATH]
       [--lua-dll PATH] [--out DIR] [--gr-func PATH]
"""
import argparse
import ctypes
import os
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
DEFAULT_ASSIGN = Path(
    r"D:\Civ5Projects\SP\SuperPower\Super Power - Remaking of World Order (v 7)"
    r"\Gameplay\Lua\Maps\AssignStartingPlots.lua")
DEFAULT_SIM = Path(
    r"D:\Civ5Projects\SP\SuperPower\Build\GreatRiverTopology\simulate.lua")
DEFAULT_LUA = Path(
    r"E:\Documents\My Games\Sid Meier's Civilization 5\MODS"
    r"\(1) CIV5MPDLL (v 72)\DLL\SP64\lua51_x64.dll")


def extract_function(text):
    lines = text.splitlines()
    start = None
    for i, line in enumerate(lines):
        if line.startswith("SP_GreatRiversPlaced = SP_GreatRiversPlaced or false;"):
            start = i
            break
    if start is None:
        raise SystemExit("SP_PlaceGreatRivers start marker not found")
    for j in range(start + 1, len(lines)):
        if lines[j].rstrip() == "end":
            return "\n".join(lines[start:j + 1]) + "\n"
    raise SystemExit("SP_PlaceGreatRivers end marker not found")


def run_lua(dll, script, env=None):
    lib = ctypes.CDLL(str(dll))
    lib.luaL_newstate.restype = ctypes.c_void_p
    lib.luaL_openlibs.argtypes = [ctypes.c_void_p]
    lib.luaL_loadfile.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.luaL_loadfile.restype = ctypes.c_int
    lib.lua_pcall.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int]
    lib.lua_pcall.restype = ctypes.c_int
    lib.lua_tolstring.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_size_t)]
    lib.lua_tolstring.restype = ctypes.c_char_p
    lib.lua_close.argtypes = [ctypes.c_void_p]
    L = lib.luaL_newstate()
    lib.luaL_openlibs(L)
    rc = lib.luaL_loadfile(L, str(script).encode("utf-8"))
    if rc == 0:
        rc = lib.lua_pcall(L, 0, 0, 0)
    err = None
    if rc != 0:
        n = ctypes.c_size_t()
        p = lib.lua_tolstring(L, -1, ctypes.byref(n))
        err = ctypes.string_at(p, n.value).decode("utf-8", "replace") if p else "unknown Lua error"
    lib.lua_close(L)
    try:
        ctypes.CDLL("msvcrt").fflush(None)
    except OSError:
        pass
    return rc, err


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--assign", default=str(DEFAULT_ASSIGN))
    ap.add_argument("--simulate", default=str(DEFAULT_SIM))
    ap.add_argument("--lua-dll", default=str(DEFAULT_LUA))
    ap.add_argument("--out", default=str(ROOT / "BuildTemp" / "R4-runs" / "20261228-topology-sim"))
    ap.add_argument("--gr-func", help="use this already extracted function instead of extracting --assign")
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    if a.gr_func:
        func = Path(a.gr_func).read_text(encoding="utf-8", errors="replace")
    else:
        func = extract_function(Path(a.assign).read_text(encoding="utf-8", errors="replace"))
    gr_path = out / "gr_func_current.lua"
    gr_path.write_text(func, encoding="utf-8")
    sim = Path(a.simulate).read_text(encoding="utf-8", errors="replace")
    sim = re.sub(r'dofile\(os\.getenv\("TEMP"\) \.\. "[^"]*"\)',
                 lambda m: "dofile([[" + gr_path.as_posix() + "]])", sim, count=1)
    sim = re.sub(r"local OUT = \[\[.*?\]\]",
                 lambda m: "local OUT = [[" + (out / "out").as_posix() + "]]", sim, count=1)
    sim = 'io.stdout:setvbuf("no")\n' + sim
    sim_path = out / "simulate_current.lua"
    sim_path.write_text(sim, encoding="utf-8")
    (out / "out").mkdir(exist_ok=True)
    print("function:", len(func.splitlines()), "lines; simulate:", sim_path)
    rc, err = run_lua(a.lua_dll, sim_path)
    print("lua rc:", rc, "error:", err)
    return rc


if __name__ == "__main__":
    sys.exit(main())
