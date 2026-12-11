"""Gather everything the console shows into site/data/.

Reads the build outputs (scores, the on-target run, firmware sizes, stack
usage, unit test results) and writes ten-minute excerpts of a few records with
their cardiologist annotations, so the page can replay them through the same
detector compiled to WebAssembly.

    python tools/site_data.py
"""
from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
import link  # noqa: E402
import mitdb  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
RAW = ROOT / "data" / "raw"
BUILD = ROOT / "build"
OUT = ROOT / "site" / "data"
EXCERPT = 10 * 60 * 360

STORIES = {
    "100": "A calm, steady rhythm with a few early beats. The baseline case.",
    "106": "Frequent premature ventricular beats of several shapes, often every other beat.",
    "105": "High-grade noise and artifact: the recording's main feature, per its own notes.",
    "108": "Tall P waves, noise and shifting beat shapes. The hardest record for this detector.",
    "203": "Multiform PVCs, axis shifts, muscle noise. The notes call it very difficult, even for humans.",
    "207": "Includes ventricular flutter, shaded on the strip; EC57 leaves those stretches out of scoring.",
    "217": "A pacemaker drives most beats; the sharp pacing spikes are part of each paced QRS.",
    "232": "Slow sinus rhythm with pauses of up to six seconds, where search-back matters.",
}


def firmware_sizes(elf: Path) -> dict:
    out = subprocess.run(["arm-none-eabi-size", "-A", str(elf)], capture_output=True, text=True, check=True).stdout
    sec = {m.group(1): int(m.group(2)) for m in re.finditer(r"^(\.\w+)\s+(\d+)", out, re.M)}
    return {"text": sec.get(".text", 0), "data": sec.get(".data", 0), "bss": sec.get(".bss", 0),
            "stack_reserved": sec.get(".stack", 0), "flash_total": 256 * 1024, "ram_total": 64 * 1024}


def stack_usage(folder: Path) -> list[dict]:
    rows = []
    for f in folder.glob("*.su"):
        for line in f.read_text().splitlines():
            loc, size, kind = line.split("\t")
            name = loc.split(":")[-1]
            rows.append({"function": name, "bytes": int(size), "kind": kind, "file": f.stem})
    return sorted(rows, key=lambda r: -r["bytes"])


def unit_results(binary: Path) -> list[dict]:
    if not binary.exists():
        return []
    out = subprocess.run([str(binary)], capture_output=True, text=True).stdout
    return [{"name": m.group(2), "ok": m.group(1) == "ok"} for m in re.finditer(r"^(ok|FAIL)\s+(\w+)", out, re.M)]


def example_frame() -> dict:
    """The first BEAT frame the device sends for record 100, byte for byte."""
    x = np.fromfile(RAW / "100.ecg", dtype="<i2")[:2000].tolist()
    wire = subprocess.run([str(BUILD / "device")], input=link.stream(x), capture_output=True, check=True).stdout
    frames = wire.split(b"\x00")
    for raw in frames:
        decoded = link.cobs_decode(raw)
        if decoded and decoded[0] == link.BEAT:
            msg = link.parse(raw + b"\x00")[0]
            return {"wire": list(raw + b"\x00"), "decoded": list(decoded), "fields": msg}
    return {}


def excerpts() -> list[dict]:
    rec_dir = OUT / "rec"
    rec_dir.mkdir(parents=True, exist_ok=True)
    index = []
    for r, story in STORIES.items():
        x = np.fromfile(RAW / f"{r}.ecg", dtype="<i2")[:EXCERPT]
        x.astype("<i2").tofile(rec_dir / f"{r}.bin")
        beats = mitdb.beats(ROOT / "data" / "mitdb" / f"{r}.atr")
        ann = [[t, mitdb.CODE_SYMBOL.get(c, "?")] for t, c in beats if t < EXCERPT]
        vf = np.fromfile(RAW / f"{r}.vf", dtype="<u4").reshape(-1, 2).tolist()
        vf = [[a, min(b, EXCERPT)] for a, b in vf if a < EXCERPT]
        h = mitdb.read_header(ROOT / "data" / "mitdb" / f"{r}.hea")
        (rec_dir / f"{r}.json").write_text(json.dumps({"record": r, "beats": ann, "vf": vf}, separators=(",", ":")))
        index.append({"record": r, "story": story, "lead": h.leads[0], "gain": h.gains[0],
                      "baseline": h.baselines[0], "samples": len(x), "patient": h.notes[0] if h.notes else ""})
    return index


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    score = json.loads((BUILD / "score.json").read_text())
    target = json.loads((BUILD / "on_target.json").read_text()) if (BUILD / "on_target.json").exists() else None
    records = {r["record"]: r for r in json.loads((RAW / "records.json").read_text())}
    for row in score["records"]:
        meta = records[row["record"]]
        row["notes"] = meta["notes"][1:] if len(meta["notes"]) > 1 else []
        row["lead"] = meta["lead"]
    doc = {
        "score": score,
        "on_target": target,
        "firmware": firmware_sizes(BUILD / "systole.elf"),
        "stack": stack_usage(BUILD / "stack")[:12],
        "unit": unit_results(BUILD / "unit"),
        "frame": example_frame(),
        "excerpts": excerpts(),
        "beat_names": mitdb.BEAT_NAMES,
        "wasm_bytes": (ROOT / "site" / "systole.wasm").stat().st_size,
    }
    (OUT / "systole.json").write_text(json.dumps(doc, separators=(",", ":")))
    print(f"wrote {OUT / 'systole.json'} and {len(doc['excerpts'])} excerpts")


if __name__ == "__main__":
    main()
