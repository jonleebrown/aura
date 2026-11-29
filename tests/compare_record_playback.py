#!/usr/bin/env python3
"""Compare bypass and low-rate record/release loop renders."""

import array
import math
import subprocess
import sys
import tempfile
from pathlib import Path

RATE = 48000
CAPTURE = 563 * 256
FRAMES = CAPTURE + RATE // 2
TAKES = 2


def load(path):
    samples = array.array("f")
    with path.open("rb") as source:
        samples.frombytes(source.read())
    if len(samples) != (FRAMES + CAPTURE) * TAKES:
        raise ValueError(f"{path}: unexpected sample count {len(samples)}")
    if not all(math.isfinite(x) for x in samples):
        raise ValueError(f"{path}: non-finite output")
    return samples


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: compare_record_playback.py bypass-render bungee-render")
    with tempfile.TemporaryDirectory(prefix="bungee-record-playback-") as directory:
        paths = [Path(directory) / "reference.bin", Path(directory) / "bungee.bin"]
        for executable, path in zip(sys.argv[1:], paths):
            subprocess.run([executable, str(path)], check=True)
        reference, candidate = map(load, paths)
        failures = []
        for take in range(TAKES):
            start = take * (FRAMES + CAPTURE)
            source = reference[start + FRAMES:start + FRAMES + CAPTURE]
            actual_source = candidate[start + FRAMES:start + FRAMES + CAPTURE]
            if source != actual_source:
                raise SystemExit(f"take {take + 1}: recordings differ")
            lo, hi = RATE // 10, CAPTURE - RATE // 10
            def error_at(samples, shift, step):
                return sum((0.5 * source[i] - samples[start + i + shift]) ** 2
                           for i in range(lo, hi, step))
            shift = min(range(-16, 17), key=lambda s: error_at(candidate, s, 16))
            energy = sum((0.5 * source[i]) ** 2 for i in range(lo, hi))
            error = error_at(candidate, shift, 1)
            rms = math.sqrt(error / energy)
            print(f"take {take + 1}: alignment {shift:+d} samples, normalized RMS {rms:.5f}")
            if rms > 0.08:
                failures.append(f"take {take + 1}: playback exceeds 8% normalized RMS error")
                wide_shift = min(range(-1024, 1025),
                                 key=lambda s: error_at(candidate, s, 96))
                wide_rms = math.sqrt(error_at(candidate, wide_shift, 1) / energy)
                print(f"take {take + 1}: wider alignment {wide_shift:+d} samples, "
                      f"normalized RMS {wide_rms:.5f} (diagnostic only)")
            bypass_rms = math.sqrt(error_at(reference, 0, 1) / energy)
            print(f"take {take + 1}: bypass error against captured input {bypass_rms:.5f}")
            post_lo, post_hi = RATE // 10, RATE // 3
            post_energy = sum((0.5 * source[i]) ** 2 for i in range(post_lo, post_hi))
            post_error = sum((0.5 * source[i] - candidate[start + CAPTURE + i + shift]) ** 2
                             for i in range(post_lo, post_hi))
            post_rms = math.sqrt(post_error / post_energy)
            print(f"take {take + 1}: post-boundary normalized RMS {post_rms:.5f}")
            if post_rms > 0.08:
                failures.append(f"take {take + 1}: playback after loop boundary differs")
        if failures:
            raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main()
