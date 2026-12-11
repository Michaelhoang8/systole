"""Run the Cortex-M3 firmware in QEMU on real records and compare it with the
same code built for this machine.

Two firmware images are built from the same sources:

* build/systole.elf talks over UART0 with an interrupt-driven receive path,
  the image a real board would run, fed through QEMU's emulated UART at a
  paced rate (see run_uart) for one minute of a few records.
* build/systole-emu.elf carries the same protocol bytes over semihosting in
  512-byte blocks, so every sample of all 48 half-hour records can stream
  through the emulated Cortex-M3.

In both cases every beat the board reports must equal build/device's byte for
byte (the final status frame carries board-only stack and timer readings, so
only its counters are compared).

    python tools/on_target.py [--records 100 101 ...] [--uart-samples 1500]
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
import link  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
UART_ELF = ROOT / "build" / "systole.elf"
EMU_ELF = ROOT / "build" / "systole-emu.elf"
DEVICE = ROOT / "build" / "device"
RAW = ROOT / "data" / "raw"
QEMU = ["qemu-system-arm", "-M", "lm3s6965evb", "-display", "none", "-monitor", "none",
        "-icount", "shift=0",  # one instruction = 1 ns of emulated time: deterministic and countable
        "-semihosting-config", "enable=on,target=native"]


def run_emu(wire: bytes) -> tuple[bytes, float]:
    with tempfile.TemporaryDirectory() as tmp:
        Path(tmp, "systole.in").write_bytes(wire)
        t0 = time.time()
        subprocess.run(QEMU + ["-serial", "null", "-kernel", str(EMU_ELF)], cwd=tmp, check=True,
                       timeout=900, capture_output=True)
        return Path(tmp, "systole.out").read_bytes(), time.time() - t0


def run_uart(wire: bytes, timeout: float = 600, gap: float = 0.02) -> tuple[bytes, float]:
    """Stream frames into the emulated UART0, one every `gap` seconds.

    QEMU hands bytes to its UART model with no baud-rate timing, and while the
    firmware sleeps between interrupts it drains them slowly, so an unpaced
    host overruns the 1 KB receive ring. A live monitor receives 64 samples
    every 178 ms; 20 ms per frame is still about 9 times faster than real time
    and runs with no overruns (which on_target checks)."""
    with tempfile.TemporaryDirectory() as tmp:
        sock_path = os.path.join(tmp, "uart")
        qemu = subprocess.Popen(QEMU + ["-chardev", f"socket,id=uart,path={sock_path},server=on,wait=on",
                                        "-serial", "chardev:uart", "-kernel", str(UART_ELF)],
                                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        while not os.path.exists(sock_path):
            time.sleep(0.02)
        s = socket.socket(socket.AF_UNIX)
        s.connect(sock_path)
        got = bytearray()

        def reader():
            while True:
                b = s.recv(65536)
                if not b:
                    return
                got.extend(b)

        t = threading.Thread(target=reader, daemon=True)
        t.start()
        while b"\x00" not in got:          # wait for HELLO: the UART is ready
            time.sleep(0.01)
        t0 = time.time()
        for f in wire.split(b"\x00")[:-1]:
            s.sendall(f + b"\x00")
            time.sleep(gap)
        try:
            qemu.wait(timeout=timeout)
        finally:
            if qemu.poll() is None:
                qemu.kill()
        t.join(2)
        s.close()
        return bytes(got), time.time() - t0


def run_host(wire: bytes) -> bytes:
    return subprocess.run([str(DEVICE)], input=wire, capture_output=True, check=True).stdout


def summarise(r: str, target: bytes, host: bytes, took: float, wire: bytes) -> dict:
    msgs = link.parse(target)
    st = next(m for m in msgs if m["type"] == "status")
    beats = [m for m in msgs if m["type"] == "beat"]
    insn = st["work_ticks"] * 1e6 / st["tick_scale"] / st["samples"] if st["tick_scale"] and st["samples"] else None
    # Every frame must match byte for byte except STATUS, whose stack and timer
    # readings exist only on the board; its counters must still agree.
    def frames(wire):
        return [f for f in wire.split(b"\x00")[:-1]]
    def counters(m):
        return {k: m[k] for k in ("samples", "beats", "bad_frames", "lost_frames")}
    hs = next(m for m in link.parse(host) if m["type"] == "status")
    same = (len(frames(target)) == len(frames(host))
            and all(a == b for a, b in zip(frames(target)[:-1], frames(host)[:-1]))
            and counters(st) == counters(hs))
    return {"record": r, "identical": same, "beats": len(beats), "samples": st["samples"],
            "bad_frames": st["bad_frames"], "lost_frames": st["lost_frames"], "overruns": st["overruns"],
            "stack_used": 4096 - 64 - st["stack_free"], "insn_per_sample": round(insn, 1) if insn else None,
            "seconds": round(took, 2), "bytes_in": len(wire), "bytes_out": len(target),
            "corrupt": sum(1 for m in msgs if m["type"] == "corrupt"), "_beats": beats}


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--records", nargs="*")
    p.add_argument("--uart-records", nargs="*", default=["100", "208", "232"])
    p.add_argument("--uart-samples", type=int, default=21600, help="samples per UART run (default: 1 minute)")
    a = p.parse_args(argv)
    if not shutil.which("qemu-system-arm"):
        print("qemu-system-arm not found"); return 2
    records = a.records or [r["record"] for r in json.loads((RAW / "records.json").read_text())]
    det = ROOT / "build" / "det_target"
    det.mkdir(parents=True, exist_ok=True)

    full = []
    for r in records:
        x = np.fromfile(RAW / f"{r}.ecg", dtype="<i2").tolist()
        wire = link.stream(x)
        target, took = run_emu(wire)
        row = summarise(r, target, run_host(wire), took, wire)
        (det / f"{r}.det").write_text("".join(f"{b['sample']} {b['rr']} {b['flags']}\n" for b in row.pop("_beats")))
        full.append(row)
        print(f"{r}: {'identical' if row['identical'] else 'DIFFERENT'}  {row['beats']:>5} beats  "
              f"{row['insn_per_sample']:.0f} instructions/sample  stack {row['stack_used']} B  {took:.1f}s", flush=True)

    uart = []
    for r in a.uart_records:
        x = np.fromfile(RAW / f"{r}.ecg", dtype="<i2")[: a.uart_samples].tolist()
        wire = link.stream(x)
        target, took = run_uart(wire)
        row = summarise(r, target, run_host(wire), took, wire)
        row.pop("_beats")
        uart.append(row)
        print(f"{r} over UART0 ({a.uart_samples} samples): {'identical' if row['identical'] else 'DIFFERENT'}  "
              f"{row['beats']} beats  {took:.1f}s", flush=True)

    out = {"emulator": full, "uart": uart,
           "elf": {k: os.path.getsize(v) for k, v in (("uart", UART_ELF), ("emu", EMU_ELF))}}
    (ROOT / "build" / "on_target.json").write_text(json.dumps(out, indent=1))
    bad = [x["record"] for x in full + uart
           if not x["identical"] or x["bad_frames"] or x["lost_frames"] or x["overruns"] or x["corrupt"]]
    if bad:
        print("problems:", bad)
        return 1
    print(f"{len(full)} full records and {len(uart)} UART runs: firmware in QEMU and host build agree byte for byte")
    return 0


if __name__ == "__main__":
    sys.exit(main())
