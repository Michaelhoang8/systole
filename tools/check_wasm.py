"""Check that the WebAssembly build of the detector (site/systole.wasm) finds
exactly the same beats as the host build on every record."""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
import wasmtime

ROOT = Path(__file__).resolve().parent.parent


def wasm_beats(path: Path, x: np.ndarray) -> list[int]:
    store = wasmtime.Store()
    inst = wasmtime.Instance(store, wasmtime.Module.from_file(store.engine, str(path)), [])
    ex = inst.exports(store)
    mem = ex["memory"]
    ex["sys_init"](store)
    sp, bp = ex["sys_samples"](store), ex["sys_beat_sample"](store)
    out: list[int] = []
    for i in range(0, len(x), 4096):
        c = x[i : i + 4096]
        mem.write(store, c.astype("<i2").tobytes(), sp)
        n = ex["sys_push"](store, len(c))
        out += np.frombuffer(mem.read(store, bp, bp + 4 * n), dtype="<u4").tolist()
    return out


def main() -> int:
    bad = []
    files = sorted((ROOT / "data" / "raw").glob("*.ecg"))
    for f in files:
        host = [int(l.split()[0]) for l in (ROOT / "build" / "det" / f"{f.stem}.det").read_text().splitlines()]
        if wasm_beats(ROOT / "site" / "systole.wasm", np.fromfile(f, dtype="<i2")) != host:
            bad.append(f.stem)
    print(f"{len(files) - len(bad)} of {len(files)} records: WebAssembly build matches the host build" + (f"; differ: {bad}" if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
