"""Per-Great-River-tile material audit: replicate CarveChannel's normalMat /
matAtValley statistics from the raw fields and report which non-normal
materials still remain at normal height in the final material map.

Usage: python r4_material_audit.py --run-dir DIR [--out report.json]
"""
import argparse
import json
import math
from collections import Counter

import numpy as np


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run-dir", required=True)
    ap.add_argument("--out")
    a = ap.parse_args()
    run = a.run_dir.rstrip("/\\")
    d = json.load(open(run + "/river-snapshot-latest.json", encoding="utf-8"))
    SX, SY = d["samplesX"], d["samplesY"]
    sx, sy, ox, oy, sz = d["sx"], d["sy"], d["ox"], d["oy"], d["sz"]
    water_z = d["waterZ"]
    raw_h = np.fromfile(run + "/river-terrain-raw.bin", dtype="<u2").reshape(SY, SX)
    fin_h = np.fromfile(run + "/river-terrain-final.bin", dtype="<u2").reshape(SY, SX)
    raw_m = np.fromfile(run + "/river-material-raw.mat", dtype=np.uint8).reshape(SY // 2, SX // 2)
    fin_m = np.fromfile(run + "/river-terrain-final.mat", dtype=np.uint8).reshape(SY // 2, SX // 2)
    great = [(p[0], p[1], p[5], p[6]) for p in d["plots"] if p[2] == 1]
    report = {"tiles": [], "summary": {}}
    tot_suspect = 0
    tot_norm = 0
    for tx, ty, tcx, tcy in great:
        R = 38.0
        tc0 = max(0, int(math.floor((tcx - R + ox) / sx)))
        tc1 = min(SX - 1, int(math.ceil((tcx + R + ox) / sx)))
        tr0 = max(0, int(math.floor((tcy - R + oy) / sy)))
        tr1 = min(SY - 1, int(math.ceil((tcy + R + oy) / sy)))
        matHist = [0] * 256
        hHist = [0] * 256
        farN = 0
        for r in range(tr0, tr1 + 1):
            py = r * sy - oy
            for c in range(tc0, tc1 + 1):
                px = c * sx - ox
                ddx = (px - tcx) / 34.0
                ddy = (py - tcy) / 34.0
                ax, ay = abs(ddx), abs(ddy)
                if ax > 0.75 or ay > 0.75 or ax + ay * 0.577 > 0.85:
                    continue
                hv = int(raw_h[r, c])
                if (hv >> 8) * sz < water_z + 0.3:
                    continue
                hHist[hv >> 8] += 1
                matHist[int(raw_m[r // 2, c // 2])] += 1
                farN += 1
        if farN < 80:
            report["tiles"].append({"tile": [tx, ty], "skipped": "farN<80", "farN": farN})
            continue
        maxByte = 255
        upper = 0
        while maxByte > 0 and (upper + hHist[maxByte]) < farN // 10:
            upper += hHist[maxByte]
            maxByte -= 1
        normalByte = 0
        bestH = 0
        for k in range(max(0, maxByte - 1), maxByte + 1):
            if hHist[k] > bestH:
                bestH = hHist[k]
                normalByte = k
        matAtNormal = [0] * 256
        matAtValley = [0] * 256
        matAtNormalN = 0
        for r in range(tr0, tr1 + 1):
            py = r * sy - oy
            for c in range(tc0, tc1 + 1):
                px = c * sx - ox
                ddx = (px - tcx) / 34.0
                ddy = (py - tcy) / 34.0
                ax, ay = abs(ddx), abs(ddy)
                if ax > 0.75 or ay > 0.75 or ax + ay * 0.577 > 0.85:
                    continue
                hb = int(raw_h[r, c]) >> 8
                m = int(raw_m[r // 2, c // 2])
                if hb == normalByte:
                    matAtNormal[m] += 1
                    matAtNormalN += 1
                elif hb < normalByte:
                    matAtValley[m] += 1
        normalMat = 0
        bestM = 0
        if matAtNormalN > 0:
            for k in range(256):
                if matAtNormal[k] > bestM:
                    bestM = matAtNormal[k]
                    normalMat = k
        else:
            for k in range(256):
                if matHist[k] > bestM:
                    bestM = matHist[k]
                    normalMat = k
        # final materials at normal height inside this tile's rough hex
        finalAtNormal = Counter()
        final37 = 0
        raw37 = 0
        normN = 0
        for r in range(tr0, tr1 + 1):
            py = r * sy - oy
            for c in range(tc0, tc1 + 1):
                px = c * sx - ox
                ddx = (px - tcx) / 34.0
                ddy = (py - tcy) / 34.0
                ax, ay = abs(ddx), abs(ddy)
                if ax > 0.75 or ay > 0.75 or ax + ay * 0.577 > 0.85:
                    continue
                fm = int(fin_m[r // 2, c // 2])
                rm = int(raw_m[r // 2, c // 2])
                if rm == 37:
                    raw37 += 1
                if fm == 37:
                    final37 += 1
                if (int(fin_h[r, c]) >> 8) == normalByte:
                    finalAtNormal[fm] += 1
                    normN += 1
        suspects = {m: n for m, n in finalAtNormal.items()
                    if m != normalMat and matAtValley[m] >= 8}
        suspectN = sum(suspects.values())
        tot_suspect += suspectN
        tot_norm += normN
        entry = {
            "tile": [tx, ty],
            "normalByte": normalByte,
            "normalMat": normalMat,
            "farN": farN,
            "matAtValley_top": sorted(
                [(m, n) for m, n in enumerate(matAtValley) if n], key=lambda x: -x[1])[:6],
            "finalAtNormal_top": finalAtNormal.most_common(8),
            "suspects": suspects,
            "suspect_n": suspectN,
            "normal_height_samples": normN,
            "raw37": raw37,
            "final37": final37,
        }
        report["tiles"].append(entry)
    report["summary"] = {
        "tiles": len(report["tiles"]),
        "normal_height_samples": tot_norm,
        "suspect_samples": tot_suspect,
        "tiles_with_suspects": [t["tile"] for t in report["tiles"] if t.get("suspect_n")],
    }
    if a.out:
        open(a.out, "w", encoding="utf-8").write(json.dumps(report, ensure_ascii=False, indent=2))
    print(json.dumps(report["summary"], ensure_ascii=False))
    for t in report["tiles"]:
        if t.get("skipped"):
            print(t["tile"], "skipped", t)
            continue
        print(f"  {tuple(t['tile'])} normalMat={t['normalMat']} normalByte={t['normalByte']} "
              f"suspect={t['suspect_n']} valley={t['matAtValley_top'][:4]} "
              f"finalTop={t['finalAtNormal_top'][:4]} raw37={t['raw37']} final37={t['final37']}")


if __name__ == "__main__":
    main()
