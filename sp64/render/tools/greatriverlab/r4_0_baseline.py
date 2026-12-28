#!/usr/bin/env python3
"""R4.0: preserve the local handoff inputs, compile the offline lab and
reproduce the R3 baseline into a new versioned directory.

The script never deletes or overwrites BuildTemp data.  A new run directory is
required; the original inputs are copied into it and hashed.

Typical usage from the repository root:
    py sp64/render/tools/greatriverlab/r4_0_baseline.py \
       --run-dir BuildTemp/R4-runs/20261228-R4.0
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve()
LAB = HERE.parent
ROOT = HERE.parents[4]
BUILDTEMP = ROOT / "BuildTemp"
MAP_IDS = ("152724", "173657")
SCENARIOS = ("isthmus", "singlelake", "twolakes", "trough", "network",
             "lake", "all", "source", "none", "two", "mid1", "mid2")
REPLAY_MODES = ("0", "1")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def file_entry(path: Path) -> dict:
    return {
        "path": str(path.relative_to(ROOT)) if path.is_relative_to(ROOT) else str(path),
        "size": path.stat().st_size,
        "sha256": sha256_file(path),
    }


def run_logged(cmd, cwd: Path, log_path: Path, env=None) -> dict:
    log_path.parent.mkdir(parents=True, exist_ok=True)
    started = time.time()
    with log_path.open("w", encoding="utf-8") as log:
        log.write("cwd: %s\n" % cwd)
        log.write("command: %s\n" % " ".join(str(x) for x in cmd))
        log.write("started: %s\n\n" % time.strftime("%Y-%m-%d %H:%M:%S"))
        log.flush()
        rc = subprocess.run([str(x) for x in cmd], cwd=str(cwd), env=env,
                            stdout=log, stderr=subprocess.STDOUT).returncode
        log.write("\nfinished: %s\nreturncode: %d\n" %
                  (time.strftime("%Y-%m-%d %H:%M:%S"), rc))
    return {"returncode": rc, "seconds": round(time.time() - started, 3),
            "log": str(log_path.relative_to(ROOT)) if log_path.is_relative_to(ROOT) else str(log_path),
            "log_sha256": sha256_file(log_path)}


def find_vcvars() -> Path:
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / \
        "Microsoft Visual Studio/Installer/vswhere.exe"
    if vswhere.exists():
        out = subprocess.check_output(
            [str(vswhere), "-latest", "-products", "*",
             "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
             "-property", "installationPath"], text=True).strip()
        if out:
            candidate = Path(out) / "VC/Auxiliary/Build/vcvars64.bat"
            if candidate.exists():
                return candidate
    candidates = list(Path(r"C:\Program Files\Microsoft Visual Studio\2022").glob(
        "*/VC/Auxiliary/Build/vcvars64.bat"))
    if not candidates:
        raise SystemExit("vcvars64.bat not found; run from a VS 2022 x64 developer shell")
    return candidates[0]


def compile_lab(run_dir: Path, log_dir: Path) -> dict:
    vcvars = find_vcvars()
    lab_dir = run_dir / "lab"
    lab_dir.mkdir(parents=True, exist_ok=True)
    obj = lab_dir / "lab.obj"
    exe = lab_dir / "lab.exe"
    cmd_file = lab_dir / "build_lab.cmd"
    includes = [
        "sp64/server/src/render", "sp64/options", "sp64/options/include",
        "sp64/models/include", "sp64/shell/common", "sp64/server/src/feed",
        "sp64/ipc", "sp64/render/include", "sp64/server/src", "sp64/ipc/include",
        "sp64/server/include",
    ]
    include_args = " ".join('/I%s' % p for p in includes)
    cmd_file.write_text(
        "@echo off\r\n"
        'call "%s"\r\n'
        "if errorlevel 1 exit /b 1\r\n"
        "cl /nologo /std:c++17 /EHsc /O2 /utf-8 %s "
        '"/Fo%s" "/Fe%s" "sp64/render/tools/greatriverlab/offline_lab.cpp"\r\n'
        % (str(vcvars), include_args, str(obj), str(exe)), encoding="utf-8")
    result = run_logged(["cmd", "/c", str(cmd_file)], ROOT, log_dir / "build_lab.log")
    result["vcvars"] = str(vcvars)
    result["exe"] = str(exe.relative_to(ROOT))
    result["exe_sha256"] = sha256_file(exe) if exe.exists() else None
    result["exe_size"] = exe.stat().st_size if exe.exists() else None
    if result["returncode"] != 0 or not exe.exists():
        raise SystemExit("lab compilation failed; see %s" % (log_dir / "build_lab.log"))
    return result


def freeze_inputs(run_dir: Path) -> dict:
    frozen = run_dir / "inputs"
    frozen.mkdir(parents=True, exist_ok=True)
    manifest = {"maps": {}, "r3_atlas": {}, "r4_handoff": None}
    for map_id in MAP_IDS:
        src = BUILDTEMP / ("river-network-20261228-" + map_id)
        dst = frozen / map_id
        dst.mkdir(parents=True, exist_ok=True)
        entries = {}
        for name in ("river-snapshot-latest.json", "river-snapshot-latest.bin",
                     "stock-river-3.txt", "server.exe"):
            source = src / name
            if not source.exists():
                continue
            target = dst / name
            if not target.exists():
                shutil.copy2(source, target)
            entries[name] = {
                "source": file_entry(source),
                "copy": file_entry(target),
            }
        manifest["maps"][map_id] = entries
    atlas = BUILDTEMP / "r3_atlas"
    atlas.mkdir(parents=True, exist_ok=True)
    for name in ("A.json", "A.mesh", "A.txt", "B.json", "B.mesh", "B.txt",
                 "CompareR3.html"):
        source = BUILDTEMP / name
        if source.exists():
            target = atlas / name
            if not target.exists():
                shutil.copy2(source, target)
            manifest["r3_atlas"][name] = {
                "source": file_entry(source), "copy": file_entry(target)}
    river_r3 = BUILDTEMP / "RiverR3" / "index.html"
    if river_r3.exists():
        manifest["r3_atlas"]["RiverR3/index.html"] = {
            "source": file_entry(river_r3)}
    handoff = LAB / "R4_HANDOFF.md"
    if handoff.exists():
        target = frozen / "R4_HANDOFF.md"
        if not target.exists():
            shutil.copy2(handoff, target)
        manifest["r4_handoff"] = {"source": file_entry(handoff),
                                  "copy": file_entry(target)}
    return manifest


def parse_metrics(log_path: Path) -> dict:
    text = log_path.read_text(encoding="utf-8", errors="replace")
    out = {}
    for key, pattern in {
        "replay_summary": r"unified=.*",
        "shared_edges": r"shared edges=.*",
        "shared_bank_edges": r"shared bank edges=.*",
        "missing": r"\d+ great river tiles, missing:.*",
        "mesh": r"mesh vb=.*",
        "carve": r"carve changed=.*",
        "paths": r"paths=\d+ decals=.*",
    }.items():
        m = re.search(pattern, text)
        if m:
            out[key] = m.group(0).strip()
    return out


def run_maps(run_dir: Path, lab_exe: Path) -> dict:
    result = {}
    for map_id in MAP_IDS:
        src = run_dir / "inputs" / map_id
        map_out = run_dir / "runs" / map_id
        map_out.mkdir(parents=True, exist_ok=True)
        driver = run_logged(
            [sys.executable, str(LAB / "replay_stock.py"), str(lab_exe),
             str(src / "river-snapshot-latest.json"), str(src / "stock-river-3.txt"),
             "--out-dir", str(map_out), "--modes", ",".join(REPLAY_MODES)],
            ROOT, map_out / "replay-driver.log")
        map_result = {"replay_driver": driver, "modes": {}}
        for mode in REPLAY_MODES:
            mode_dir = map_out / ("mode" + mode)
            replay_log = mode_dir / ("replay-mode" + mode + ".log")
            report = run_logged(
                [sys.executable, str(LAB / "network_report.py"),
                 str(mode_dir / "river-snapshot-latest.json")],
                mode_dir, mode_dir / "network_report.log")
            entry = {
                "replay_log": str(replay_log.relative_to(ROOT)),
                "replay_metrics": parse_metrics(replay_log) if replay_log.exists() else {},
                "network_report": report,
                "network_report_metrics": parse_metrics(mode_dir / "network_report.log"),
                "artifacts": {
                    name: file_entry(mode_dir / name)
                    for name in ("river-snapshot-latest.json", "river-snapshot-latest.bin",
                                 "river-snapshot-latest.mesh", "river-snapshot-latest.svg")
                    if (mode_dir / name).exists()
                },
            }
            map_result["modes"][mode] = entry
        result[map_id] = map_result
    return result


def run_scenarios(run_dir: Path, lab_exe: Path) -> dict:
    scenario_dir = run_dir / "scenarios"
    scenario_dir.mkdir(parents=True, exist_ok=True)
    local_lab = scenario_dir / lab_exe.name
    shutil.copy2(lab_exe, local_lab)
    result = {}
    for case in SCENARIOS:
        out = scenario_dir / (case + ".json")
        prefix = scenario_dir / case
        log_path = scenario_dir / ("scenario-" + case + ".log")
        run = run_logged([str(local_lab), str(out), str(prefix), case],
                         scenario_dir, log_path)
        result[case] = {"run": run, "metrics": parse_metrics(log_path),
                        "json": str(out.relative_to(ROOT)) if out.exists() else None}
    return result


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--run-dir", default=None,
                    help="new versioned output directory (must not exist)")
    ap.add_argument("--no-compile", action="store_true")
    ap.add_argument("--skip-scenarios", action="store_true")
    args = ap.parse_args()
    stamp = time.strftime("%Y%m%d-%H%M%S")
    run_dir = Path(args.run_dir) if args.run_dir else \
        BUILDTEMP / "R4-runs" / (stamp + "-R4.0")
    if not run_dir.is_absolute():
        run_dir = ROOT / run_dir
    if run_dir.exists():
        raise SystemExit("refusing to reuse existing run directory: %s" % run_dir)
    run_dir.mkdir(parents=True)
    log_dir = run_dir / "logs"
    log_dir.mkdir()
    git_head = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT,
                                       text=True).strip()
    git_status = subprocess.check_output(["git", "status", "--short"], cwd=ROOT,
                                         text=True)
    manifest = {
        "stage": "R4.0",
        "started": time.strftime("%Y-%m-%d %H:%M:%S"),
        "git_head": git_head,
        "git_status": git_status,
        "python": sys.version,
        "inputs": freeze_inputs(run_dir),
    }
    manifest_path = run_dir / "manifest.json"
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2),
                             encoding="utf-8")
    if args.no_compile:
        lab_exe = run_dir / "lab" / "lab.exe"
        if not lab_exe.exists():
            raise SystemExit("--no-compile requires %s" % lab_exe)
        manifest["build"] = {"skipped": True, "exe": str(lab_exe.relative_to(ROOT)),
                             "exe_sha256": sha256_file(lab_exe)}
    else:
        manifest["build"] = compile_lab(run_dir, log_dir)
        lab_exe = ROOT / manifest["build"]["exe"]
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2),
                             encoding="utf-8")
    manifest["runs"] = run_maps(run_dir, lab_exe)
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2),
                             encoding="utf-8")
    if not args.skip_scenarios:
        manifest["scenarios"] = run_scenarios(run_dir, lab_exe)
    manifest["finished"] = time.strftime("%Y-%m-%d %H:%M:%S")
    manifest_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2),
                             encoding="utf-8")
    print("R4.0 run written to", run_dir)
    for map_id, m in manifest.get("runs", {}).items():
        for mode, e in m["modes"].items():
            print(map_id, "mode", mode, e["replay_metrics"], e["network_report_metrics"])
    print("manifest:", manifest_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
