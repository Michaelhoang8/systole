"""Score detected beats against the reference annotations, beat by beat.

A reference beat counts as found when a detection lies within 150 ms of it
(ANSI/AAMI EC57). Each detection can match one reference beat only. The whole
record is scored, start-up included. As EC57 requires, episodes of ventricular
flutter or fibrillation (marked in the annotations) are left out: they have no
ordinary beats to find.

    python tools/score.py DETECTIONS_DIR [--raw data/raw] [--json out.json]

DETECTIONS_DIR holds RECORD.det files, one "sample rr flags" line per beat.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import numpy as np

TOL = 54  # 150 ms at 360 Hz


def load_det(path: Path) -> np.ndarray:
    if not path.exists() or path.stat().st_size == 0:
        return np.zeros(0, dtype=np.int64)
    return np.loadtxt(path, dtype=np.int64, ndmin=2)[:, 0]


def match(ref: np.ndarray, det: np.ndarray, tol: int = TOL):
    """Greedy nearest matching in time order. Returns (tp, fn_idx, fp_idx)."""
    used = np.zeros(len(det), dtype=bool)
    missed = []
    j = 0
    for i, r in enumerate(ref):
        while j < len(det) and det[j] < r - tol:
            j += 1
        best, k = None, j
        while k < len(det) and det[k] <= r + tol:
            if not used[k] and (best is None or abs(det[k] - r) < abs(det[best] - r)):
                best = k
            k += 1
        if best is None:
            missed.append(i)
        else:
            used[best] = True
    return len(ref) - len(missed), np.array(missed, dtype=np.int64), np.flatnonzero(~used)


def score(det_dir: Path, raw: Path) -> dict:
    records = json.loads((raw / "records.json").read_text())
    rows = []
    for rec in records:
        r = rec["record"]
        ref = np.fromfile(raw / f"{r}.beats", dtype="<u4").astype(np.int64)
        det = load_det(det_dir / f"{r}.det")
        vf = np.fromfile(raw / f"{r}.vf", dtype="<u4").reshape(-1, 2) if (raw / f"{r}.vf").exists() else np.zeros((0, 2))
        def outside(x):
            keep = np.ones(len(x), dtype=bool)
            for a, b in vf:
                keep &= ~((x >= a) & (x <= b))
            return x[keep]
        excluded = len(ref) - len(outside(ref))
        ref, det = outside(ref), outside(det)
        tp, fn, fp = match(ref, det)
        rows.append({"record": r, "paced": rec["paced"], "beats": len(ref), "detected": len(det),
                     "vf_seconds": round(float(sum(b - a for a, b in vf)) / 360, 1), "excluded_beats": excluded,
                     "tp": tp, "fn": len(fn), "fp": len(fp),
                     "se": tp / len(ref) if len(ref) else 1.0,
                     "ppv": tp / (tp + len(fp)) if tp + len(fp) else 1.0})

    def total(sel):
        tp = sum(x["tp"] for x in sel); fn = sum(x["fn"] for x in sel); fp = sum(x["fp"] for x in sel)
        return {"records": len(sel), "beats": tp + fn, "tp": tp, "fn": fn, "fp": fp,
                "se": tp / (tp + fn), "ppv": tp / (tp + fp), "f1": 2 * tp / (2 * tp + fn + fp)}

    return {"all_48": total(rows), "unpaced_44": total([x for x in rows if not x["paced"]]), "records": rows}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("det_dir", type=Path)
    p.add_argument("--raw", type=Path, default=Path("data/raw"))
    p.add_argument("--json", type=Path)
    p.add_argument("--worst", type=int, default=8)
    p.add_argument("--min-se", type=float, help="fail if sensitivity over all 48 records drops below this")
    p.add_argument("--min-ppv", type=float, help="fail if precision over all 48 records drops below this")
    a = p.parse_args(argv)
    s = score(a.det_dir, a.raw)
    for k in ("all_48", "unpaced_44"):
        t = s[k]
        print(f"{k:<11} beats {t['beats']:>7,}  missed {t['fn']:>5,}  extra {t['fp']:>5,}  "
              f"sensitivity {t['se']*100:6.2f}%  precision {t['ppv']*100:6.2f}%")
    worst = sorted(s["records"], key=lambda x: x["fn"] + x["fp"], reverse=True)[: a.worst]
    print("worst:", ", ".join(f"{x['record']} (-{x['fn']} +{x['fp']})" for x in worst))
    if a.json:
        a.json.write_text(json.dumps(s, indent=1))
    t = s["all_48"]
    if (a.min_se and t["se"] < a.min_se) or (a.min_ppv and t["ppv"] < a.min_ppv):
        print(f"below the required score (sensitivity >= {a.min_se}, precision >= {a.min_ppv})")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
