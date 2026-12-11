"""The Python side: annotation reading, the EC57 matcher and the host protocol code."""
import struct
import sys
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import link  # noqa: E402
import mitdb  # noqa: E402
import score  # noqa: E402

HAVE_DATA = (ROOT / "data" / "mitdb" / "100.hea").exists()


def test_matcher_counts_hits_misses_and_extras():
    ref = np.array([100, 400, 700, 1000])
    det = np.array([110, 455, 690, 695, 1200])         # 455 is 55 samples late: just outside 150 ms
    tp, fn, fp = score.match(ref, det)
    assert tp == 2                                      # 100 and 700
    assert list(fn) == [1, 3]                           # 400 and 1000 missed
    assert list(fp) == [1, 2, 4]                        # 455, 690 (700 takes the nearer 695), 1200


def test_matcher_tolerance_is_inclusive_at_150_ms():
    tp, fn, fp = score.match(np.array([1000]), np.array([1000 + score.TOL]))
    assert (tp, len(fn), len(fp)) == (1, 0, 0)


def test_one_detection_cannot_match_two_beats():
    tp, fn, fp = score.match(np.array([100, 120]), np.array([110]))
    assert tp == 1 and len(fn) == 1 and len(fp) == 0


@pytest.mark.parametrize("payload", [b"", b"\x00", b"\x00\x00", bytes(range(256)), b"\x11" * 254, b"\x11" * 600])
def test_cobs_round_trip_and_no_zeros(payload):
    enc = link.cobs_encode(payload)
    assert 0 not in enc
    assert link.cobs_decode(enc) == payload


def test_crc_matches_the_standard_check_value():
    assert link.crc16(b"123456789") == 0x29B1


def test_stream_frames_samples_in_64s_and_ends():
    wire = link.stream(list(range(130)))
    frames = [link.cobs_decode(f) for f in wire.split(b"\x00")[:-1]]
    assert [f[0] for f in frames] == [link.SAMPLES] * 3 + [link.END]
    assert [len(f) - 5 for f in frames] == [128, 128, 4, 0]
    assert [struct.unpack("<H", f[1:3])[0] for f in frames] == [0, 1, 2, 3]


@pytest.mark.skipif(not HAVE_DATA, reason="MIT-BIH records not downloaded")
def test_records_match_their_header_checksums():
    assert mitdb.verify(ROOT / "data" / "mitdb") == []


@pytest.mark.skipif(not HAVE_DATA, reason="MIT-BIH records not downloaded")
def test_beat_total_is_the_published_109494():
    total = sum(len(mitdb.beats(ROOT / "data" / "mitdb" / f"{r}.atr")) for r in mitdb.RECORDS)
    assert total == 109_494
