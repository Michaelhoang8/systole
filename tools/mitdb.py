"""Read MIT-BIH Arrhythmia Database records (WFDB format 212 signals and MIT
annotation files), check them against the checksums in their headers, and
export them in the small formats the firmware tools use.

    python tools/mitdb.py verify  data/mitdb           # every checksum must match
    python tools/mitdb.py export  data/mitdb data/raw  # .ecg (int16) + .beats (uint32) per record
"""
from __future__ import annotations

import argparse
import json
import sys
from dataclasses import dataclass
from pathlib import Path

import numpy as np

RECORDS = [
    "100", "101", "102", "103", "104", "105", "106", "107", "108", "109", "111", "112", "113", "114",
    "115", "116", "117", "118", "119", "121", "122", "123", "124", "200", "201", "202", "203", "205",
    "207", "208", "209", "210", "212", "213", "214", "215", "217", "219", "220", "221", "222", "223",
    "228", "230", "231", "232", "233", "234",
]
PACED = {"102", "104", "107", "217"}  # left out of the standard 44-record evaluation

# Annotation codes that mark a heartbeat (WFDB ecgcodes.h). Everything else is
# not a beat: rhythm changes, noise, comments, non-conducted P waves (x) and
# ventricular flutter waves (!), which have no QRS complex to detect.
BEAT_CODES = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 25, 34, 35, 38, 41}
CODE_SYMBOL = {1: "N", 2: "L", 3: "R", 4: "a", 5: "V", 6: "F", 7: "J", 8: "A", 9: "S", 10: "E",
               11: "j", 12: "/", 13: "Q", 25: "B", 34: "e", 35: "n", 38: "f", 41: "r"}
BEAT_NAMES = {"N": "normal", "L": "left bundle branch block", "R": "right bundle branch block",
              "a": "aberrated atrial premature", "V": "premature ventricular", "F": "fusion",
              "J": "nodal premature", "A": "atrial premature", "S": "supraventricular premature",
              "E": "ventricular escape", "j": "nodal escape", "/": "paced", "Q": "unclassifiable",
              "e": "atrial escape", "f": "fusion of paced and normal"}


@dataclass
class Header:
    name: str
    fs: int
    length: int
    gains: list[float]
    baselines: list[int]
    checksums: list[int]
    leads: list[str]
    notes: list[str]


def read_header(path: Path) -> Header:
    lines = [l.rstrip("\n") for l in path.read_text().splitlines()]
    name, nsig, fs, length = lines[0].split()[:4]
    gains, baselines, checks, leads = [], [], [], []
    for l in lines[1 : 1 + int(nsig)]:
        f = l.split()
        assert f[1] == "212", f"{path}: only format 212 is supported"
        gains.append(float(f[2].split("(")[0]))
        baselines.append(int(f[4]))
        checks.append(int(f[6]))
        leads.append(f[8])
    notes = [l[1:].strip() for l in lines[1 + int(nsig) :] if l.startswith("#")]
    return Header(name, int(fs), int(length), gains, baselines, checks, leads, notes)


def read_signals(path: Path, n: int) -> np.ndarray:
    """Format 212: two 12-bit two's-complement samples packed into three bytes."""
    raw = np.fromfile(path, dtype=np.uint8)
    raw = raw[: (len(raw) // 3) * 3].reshape(-1, 3).astype(np.int32)
    a = raw[:, 0] | ((raw[:, 1] & 0x0F) << 8)
    b = raw[:, 2] | ((raw[:, 1] & 0xF0) << 4)
    out = np.stack([a, b], axis=1)
    out = np.where(out > 2047, out - 4096, out)
    return out[:n].astype(np.int16)


def checksum(x: np.ndarray) -> int:
    """WFDB checksum: the sum of all samples, kept as a signed 16-bit number."""
    s = int(np.sum(x.astype(np.int64))) & 0xFFFF
    return s - 0x10000 if s >= 0x8000 else s


def read_annotations(path: Path) -> list[tuple[int, int]]:
    """MIT format: 16-bit little-endian words, 6-bit code and 10-bit time delta."""
    words = np.fromfile(path, dtype="<u2")
    out, t, i = [], 0, 0
    while i < len(words):
        w = int(words[i])
        code, delta = w >> 10, w & 0x3FF
        if code == 0 and delta == 0:
            break
        if code == 59:  # SKIP: next two words hold a 32-bit interval
            t += (int(words[i + 1]) << 16) | int(words[i + 2])
            i += 3
            continue
        if code in (60, 61, 62):  # NUM, SUB, CHN: no time change
            i += 1
            continue
        if code == 63:  # AUX: text follows, padded to a whole word
            i += 1 + (delta + 1) // 2
            continue
        t += delta
        out.append((t, code))
        i += 1
    return out


def beats(path: Path) -> list[tuple[int, int]]:
    return [(t, c) for t, c in read_annotations(path) if c in BEAT_CODES]


def vf_spans(path: Path, length: int) -> list[tuple[int, int]]:
    """Episodes of ventricular flutter or fibrillation, between VFON (32) and VFOFF (33)."""
    spans, start = [], None
    for t, c in read_annotations(path):
        if c == 32 and start is None:
            start = t
        elif c == 33 and start is not None:
            spans.append((start, t)); start = None
    if start is not None:
        spans.append((start, length))
    return spans


def verify(folder: Path) -> list[str]:
    problems = []
    for r in RECORDS:
        h = read_header(folder / f"{r}.hea")
        x = read_signals(folder / f"{r}.dat", h.length)
        for k in range(2):
            got = checksum(x[:, k])
            if got != h.checksums[k] or len(x) != h.length:
                problems.append(f"{r} signal {k}: checksum {got} != {h.checksums[k]}")
    return problems


def export(folder: Path, out: Path) -> None:
    """Write each record's first lead as raw int16 samples and its beat times as uint32."""
    out.mkdir(parents=True, exist_ok=True)
    index = []
    for r in RECORDS:
        h = read_header(folder / f"{r}.hea")
        x = read_signals(folder / f"{r}.dat", h.length)
        x[:, 0].astype("<i2").tofile(out / f"{r}.ecg")
        b = beats(folder / f"{r}.atr")
        np.array([t for t, _ in b], dtype="<u4").tofile(out / f"{r}.beats")
        np.array([c for _, c in b], dtype="u1").tofile(out / f"{r}.codes")
        spans = vf_spans(folder / f"{r}.atr", h.length)
        np.array(spans, dtype="<u4").reshape(-1, 2).tofile(out / f"{r}.vf")
        index.append({"record": r, "lead": h.leads[0], "fs": h.fs, "samples": h.length,
                      "beats": len(b), "paced": r in PACED, "vf_episodes": len(spans), "notes": h.notes})
    (out / "records.json").write_text(json.dumps(index, indent=1))


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("command", choices=["verify", "export"])
    p.add_argument("folder", type=Path)
    p.add_argument("out", type=Path, nargs="?")
    a = p.parse_args(argv)
    if a.command == "verify":
        bad = verify(a.folder)
        print("\n".join(bad) or f"all {len(RECORDS) * 2} signal checksums match their headers")
        sys.exit(1 if bad else 0)
    export(a.folder, a.out)


if __name__ == "__main__":
    main()
