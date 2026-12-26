#!/usr/bin/env python3
"""Exhaustive small-depth digital clock-interleaving model (not RTL/formal CDC).
State contains binary owner pointers, both two-stage Gray synchronizers, and
registered full/empty. Each transition permits either/both clock edges with
all requested input/output handshakes; simultaneous edges sample old state.
Independent occupancy is tracked as a reference count. No metastability or
physical inter-bit skew is represented.
"""
from collections import deque
import json
import argparse


def gray(x):
    return x ^ (x >> 1)


def verify(depth):
    mask = 2 * depth - 1
    full_mask = depth | (depth >> 1)
    # w, r, r_w_stage1, r_w_stage2, w_r_stage1, w_r_stage2, full, empty, occupancy
    initial = (0, 0, 0, 0, 0, 0, False, True, 0)
    visited = {initial}
    queue = deque([initial])
    edges = simultaneous = full_edges = empty_edges = 0
    while queue:
        w, r, rw1, rw2, wr1, wr2, full, empty, count = state = queue.popleft()
        assert 0 <= count <= depth
        assert (w - r) & mask == count
        # Pessimistic flags are allowed, optimistic flags are not.
        assert count != depth or full, state
        assert count != 0 or empty, state
        for write_edge, read_edge in ((1, 0), (0, 1), (1, 1)):
            for request in range(1 + write_edge):
                for ready in range(1 + read_edge):
                    push = bool(write_edge and request and not full)
                    pop = bool(read_edge and ready and not empty)
                    nw, nr = (w + push) & mask, (r + pop) & mask
                    assert not push or count < depth
                    assert not pop or count > 0
                    if push and pop:
                        assert (w % depth) != (r % depth)
                    assert (gray(w) ^ gray(nw)).bit_count() <= 1
                    assert (gray(r) ^ gray(nr)).bit_count() <= 1
                    nxt = (nw, nr,
                           gray(r) if write_edge else rw1,
                           rw1 if write_edge else rw2,
                           gray(w) if read_edge else wr1,
                           wr1 if read_edge else wr2,
                           gray(nw) == (rw2 ^ full_mask) if write_edge else full,
                           gray(nr) == wr2 if read_edge else empty,
                           count + push - pop)
                    edges += 1
                    simultaneous += push and pop
                    full_edges += write_edge and full and request
                    empty_edges += read_edge and empty and ready
                    if nxt not in visited:
                        visited.add(nxt)
                        queue.append(nxt)
    assert simultaneous and full_edges and empty_edges
    return {"depth": depth, "states": len(visited), "transitions": edges,
            "simultaneous_transfers": simultaneous, "full_rejections": full_edges,
            "empty_rejections": empty_edges}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output")
    args = parser.parse_args()
    report = {"schema": "async-fifo-digital-interleavings-v1",
              "cases": [verify(depth) for depth in (2, 4, 8)],
              "limitations": ["software model, not RTL", "ideal edge sampling",
                              "common reset, no metastability or physical skew"]}
    print(json.dumps(report, indent=2))
    if args.output:
        with open(args.output, "w", encoding="utf-8") as file:
            json.dump(report, file, indent=2)
            file.write("\n")


if __name__ == "__main__":
    main()
