"""Does it still count properly when the person's moving?

Runs the detector on the MIT-BIH Noise Stress Test Database: two ordinary recordings with real
electrode noise added, at six strengths. The first five minutes of each are clean, so they're left out.

    python tools/shake.py            writes site/data/shake.json
"""
from __future__ import annotations

import base64
import json
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from mitdb import beats, checksum, read_signals  # noqa: E402
from score import match  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
DATA, OUT = ROOT / "data" / "nstdb", ROOT / "site" / "data" / "shake.json"
BASE = "https://physionet.org/files/nstdb/1.0.0"
LEVELS = {"24": 24, "18": 18, "12": 12, "06": 6, "00": 0, "_6": -6}
FS, QUIET = 360, 5 * 60 * 360
LISTEN = 60                     # seconds of each recording the page gets


def fetch(name: str) -> Path:
    path = DATA / name
    if not path.exists():
        DATA.mkdir(parents=True, exist_ok=True)
        for wait in (5, 15, 30, 60, 90, None):          # the site is often busy
            try:
                path.write_bytes(urllib.request.urlopen(f"{BASE}/{name}", timeout=60).read())
                break
            except OSError:
                if wait is None:
                    raise
                time.sleep(wait)
    return path


def load(name: str) -> np.ndarray:
    """The first lead. The noisiest recordings are too tall for 12 bits, so those are kept in 16."""
    head = [line.split() for line in fetch(f"{name}.hea").read_text().splitlines()]
    length, kind, want = int(head[0][3]), head[1][1], int(head[1][6])
    if kind == "212":
        x = read_signals(fetch(f"{name}.dat"), length)[:, 0]
    elif kind == "16":
        x = np.fromfile(fetch(f"{name}.dat"), dtype="<i2").reshape(-1, 2)[:length, 0]
    else:
        raise SystemExit(f"{name}: can't read format {kind}")
    assert checksum(x) == want, f"{name} was damaged on the way"
    return x


def detect(x: np.ndarray) -> np.ndarray:
    tmp = ROOT / "build" / "shake.ecg"
    tmp.parent.mkdir(exist_ok=True)
    x.astype("<i2").tofile(tmp)
    said = subprocess.run([ROOT / "build" / "detect", tmp], capture_output=True, text=True, check=True).stdout.split("\n")
    return np.array([int(line.split()[0]) for line in said if line], dtype=np.int64)


def noisy(times: np.ndarray) -> np.ndarray:
    """After five quiet minutes the noise comes and goes, two minutes on and two off."""
    return (times >= QUIET) & ((times - QUIET) // (2 * 60 * FS) % 2 == 0)


def main() -> None:
    rows, listen = [], {}
    for rec in ("118", "119"):
        for tag, db in LEVELS.items():
            name = f"{rec}e{tag}"
            ref = np.array([t for t, _ in beats(fetch(f"{name}.atr"))], dtype=np.int64)
            ecg = load(name)
            got = detect(ecg)
            stem = ROOT / "build" / "shaken" / f"{rec}_{db}"        # tools/still.mjs reads these
            stem.parent.mkdir(parents=True, exist_ok=True)
            ecg.astype("<i2").tofile(f"{stem}.ecg")
            ref.astype("<u4").tofile(f"{stem}.beats")
            Path(f"{stem}.det").write_text("".join(f"{t}\n" for t in got))
            a, b = ref[noisy(ref)], got[noisy(got)]
            found, missed, extra = match(a, b)
            rows.append({"record": rec, "db": db, "beats": len(a), "found": int(found), "missed": len(missed), "extra": len(extra)})
    pack = lambda x: base64.b64encode(x.astype("<i2").tobytes()).decode()  # noqa: E731
    start, n = QUIET - LISTEN * FS, LISTEN * FS
    for rec in ("118", "119"):
        x = load(f"{rec}e24")[start:start + n]
        ref = np.array([t for t, _ in beats(fetch(f"{rec}e24.atr"))], dtype=np.int64)
        ref = ref[(ref >= start) & (ref < start + n)] - start
        listen[rec] = {"ecg": pack(x), "beats": ref.tolist()}
    noise = {}
    for name in ("em", "ma", "bw"):
        x = load(name)[:n].astype(np.float64)
        x -= np.median(x)
        noise[name] = {"signal": pack(np.clip(x, -2047, 2047)), "rms": round(float(np.sqrt(np.mean(x ** 2))), 2)}
    total = []
    for db in LEVELS.values():
        sel = [r for r in rows if r["db"] == db]
        s = {k: sum(r[k] for r in sel) for k in ("beats", "found", "missed", "extra")}
        total.append({"db": db, **s})
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps({"fs": FS, "rows": rows, "total": total, "ecg": listen, "noise": noise}))
    for t in total:
        print(t)


if __name__ == "__main__":
    main()
