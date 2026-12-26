#!/usr/bin/env python3
"""Independent arbitrary-precision oracle for the generated stream corpus."""
import argparse
import struct
from pathlib import Path

MASK64 = (1 << 64) - 1
MASK32 = (1 << 32) - 1


def check(path):
    rows = iter(path.read_text().splitlines())
    batches = int(next(rows))
    total = errors = empty = saturated = 0
    for batch in range(batches):
        n, error_field, ranks, candidates, sat_field, first = next(rows).split()
        n, error_field, ranks, candidates, sat_field = map(int, (n, error_field, ranks, candidates, sat_field))
        first = int(first, 16)
        error = not first
        results = []
        actual_sat = 0
        for i in range(n):
            row = next(rows).split()
            if len(row) != 17:
                raise ValueError(f"batch {batch} frame {i}: invalid columns")
            seq, _, _, _, instrument, kind, side = struct.unpack("<QQqqIBB", bytes.fromhex(row[0])[::-1])
            ds, eligible, buy, sell = int(row[1], 16), int(row[2]), int(row[3], 16), int(row[4], 16)
            def signed32(x):
                v = int(x, 16)
                return v - (1 << 32) if v >= 1 << 31 else v
            g, f, q, p, a, l, wg, wf, wq, wp, wa, wl = map(signed32, row[5:])
            expected = (first + i) & MASK64
            bad = (not seq or not instrument or not 1 <= kind <= 5 or side > 1
                   or seq != expected or seq != ds
                   or (eligible and (g <= f or f < 0 or q <= 0 or a < 0 or l < 0
                                     or not buy or not sell or buy == sell)))
            if eligible and not error and not bad:
                clipped = False
                def clamp(v):
                    nonlocal clipped
                    clipped |= not -(1 << 31) <= v <= (1 << 31) - 1
                    return max(-(1 << 31), min((1 << 31) - 1, v))
                score = clamp(clamp(g * wg) - clamp(f * wf))
                score = clamp(score + clamp(q * wq))
                score = clamp(score - clamp(clamp(min(abs(p), (1 << 31) - 1) * q) * wp))
                score = clamp(score - clamp(a * wa))
                score = clamp(score - clamp(l * wl))
                results.append((seq, instrument, buy, sell, score, g - f, q))
                actual_sat += int(clipped)
            error |= bad or (expected == MASK64 and i + 1 != n)
        actual_ranks = [] if error else sorted(
            results, key=lambda t: (-t[4], -t[5], -t[6], t[2], t[3], t[1], t[0])
        )[:4]
        if (bool(error_field), ranks, candidates, sat_field) != (bool(error), len(actual_ranks), len(results), actual_sat):
            raise ValueError(f"batch {batch}: aggregate mismatch")
        for expected in actual_ranks:
            actual = tuple(int(x, 16) for x in next(rows).split())
            formatted = tuple(v & (MASK64 if i == 0 else MASK32) for i, v in enumerate(expected))
            if actual != formatted:
                raise ValueError(f"batch {batch}: rank mismatch")
        total += n
        errors += bool(error)
        empty += not actual_ranks and not error
        saturated += actual_sat
    if next(rows, None) is not None or not all((total, errors, empty, saturated)):
        raise ValueError("incomplete coverage or unexpected trailing records")
    print(f"PASS independent oracle: {batches} batches, {total} frames, {errors} invalid batches, "
          f"{empty} empty batches, {saturated} saturated candidates")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("vectors", type=Path)
    check(parser.parse_args().vectors)
