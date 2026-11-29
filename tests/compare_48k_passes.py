#!/usr/bin/env python3
"""Compare three 48 kHz loop passes to the captured input."""

import array
import math
import subprocess
import sys
import tempfile
from pathlib import Path

RATE = 48000
CAPTURE = 563 * 256
PASSES = 3
TAKES = 1
MARGIN = RATE // 10


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: compare_48k_passes.py render-executable")
    with tempfile.TemporaryDirectory(prefix="bungee-48k-passes-") as directory:
        path = Path(directory) / "render.bin"
        subprocess.run([sys.argv[1], str(path)], check=True)
        samples = array.array("f")
        with path.open("rb") as source:
            samples.frombytes(source.read())
    if len(samples) != TAKES * (PASSES + 1) * CAPTURE:
        raise SystemExit(f"unexpected sample count: {len(samples)}")
    if not all(math.isfinite(sample) for sample in samples):
        raise SystemExit("render contains non-finite samples")

    failures = []
    for take in range(TAKES):
        offset = take * (PASSES + 1) * CAPTURE
        source = samples[offset + PASSES * CAPTURE:offset + (PASSES + 1) * CAPTURE]
        lo, hi = MARGIN, CAPTURE - MARGIN
        energy = sum((0.5 * source[i]) ** 2 for i in range(lo, hi))
        if energy == 0:
            raise SystemExit(f"take {take + 1}: silent captured source")
        for loop in range(PASSES):
            start = offset + loop * CAPTURE

            def error(shift, step):
                return sum((0.5 * source[i] - samples[start + i + shift]) ** 2
                           for i in range(lo, hi, step))

            shift = min(range(-16, 17), key=lambda s: error(s, 16))
            rms = math.sqrt(error(shift, 1) / energy)
            print(f"take {take + 1}, pass {loop + 1}: "
                  f"alignment {shift:+d}, normalized RMS {rms:.5f}")
            if rms > 0.08:
                failures.append(f"take {take + 1}, pass {loop + 1} exceeds 8% RMS")
            if loop:
                seam_end = RATE // 25
                seam_energy = sum((0.5 * source[i]) ** 2 for i in range(seam_end))
                if seam_energy == 0:
                    raise SystemExit("silent source at loop boundary")
                seam_error = sum((0.5 * source[i] - samples[start + i + shift]) ** 2
                                 for i in range(seam_end))
                seam_rms = math.sqrt(seam_error / seam_energy)
                print(f"  first 40 ms after boundary: normalized RMS {seam_rms:.5f}")
                if seam_rms > 0.08:
                    failures.append(f"take {take + 1}, pass {loop + 1} boundary exceeds 8% RMS")
    if failures:
        raise SystemExit("\n".join(failures))


if __name__ == "__main__":
    main()
