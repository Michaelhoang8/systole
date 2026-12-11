"""The monitor's serial protocol from the host side: COBS frames with CRC-16."""
from __future__ import annotations

import struct

SAMPLES, RESET, END, BEAT, STATUS, HELLO = 0x01, 0x02, 0x03, 0x81, 0x82, 0x83


def crc16(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def cobs_encode(data: bytes) -> bytes:
    out, block = bytearray(), bytearray()
    for b in data:
        if b == 0:
            out += bytes([len(block) + 1]) + block; block = bytearray()
        else:
            block.append(b)
            if len(block) == 254:
                out += bytes([255]) + block; block = bytearray()
    out += bytes([len(block) + 1]) + block
    return bytes(out)


def cobs_decode(data: bytes) -> bytes:
    out, i = bytearray(), 0
    while i < len(data):
        code = data[i]; i += 1
        out += data[i : i + code - 1]; i += code - 1
        if code != 255 and i < len(data):
            out.append(0)
    return bytes(out)


def frame(kind: int, seq: int, payload: bytes = b"") -> bytes:
    body = struct.pack("<BH", kind, seq & 0xFFFF) + payload
    return cobs_encode(body + struct.pack("<H", crc16(body))) + b"\x00"


def stream(samples, chunk: int = 64) -> bytes:
    """Every frame the host sends for a record: its samples, then END."""
    out, seq = bytearray(), 0
    for i in range(0, len(samples), chunk):
        out += frame(SAMPLES, seq, struct.pack(f"<{len(samples[i:i+chunk])}h", *samples[i : i + chunk])); seq += 1
    out += frame(END, seq)
    return bytes(out)


def parse(wire: bytes) -> list[dict]:
    """Decode the device's replies, checking every CRC."""
    msgs = []
    for raw in wire.split(b"\x00")[:-1]:
        f = cobs_decode(raw)
        if len(f) < 5 or struct.unpack("<H", f[-2:])[0] != crc16(f[:-2]):
            msgs.append({"type": "corrupt"}); continue
        kind, seq = struct.unpack("<BH", f[:3]); p = f[3:-2]
        if kind == BEAT:
            s, rr, hr, fl = struct.unpack("<IHHB", p)
            msgs.append({"type": "beat", "seq": seq, "sample": s, "rr": rr, "bpm": hr / 10, "flags": fl})
        elif kind == STATUS:
            k = ["samples", "beats", "bad_frames", "lost_frames", "overruns", "stack_free", "work_ticks", "tick_scale"]
            msgs.append({"type": "status", **dict(zip(k, struct.unpack("<IIHHHHII", p)))})
        elif kind == HELLO:
            msgs.append({"type": "hello", "version": p[0], "fs": p[1] * 10})
    return msgs
