#!/usr/bin/env python3
"""Executable packet/FIFO contract model; this does NOT simulate the RTL."""
import argparse
import collections
import random
import struct
from dataclasses import dataclass
from pathlib import Path


@dataclass(frozen=True)
class Word:
    data: bytes
    keep: int
    last: bool
    batch_last: bool


@dataclass(frozen=True)
class Frame:
    data: bytes
    malformed: bool
    batch_last: bool


def frames_from_vectors(path):
    rows = iter(path.read_text().splitlines())
    for _ in range(int(next(rows))):
        n, _, ranks, *_ = next(rows).split()
        packets = []
        for i in range(int(n)):
            row = next(rows).split()
            raw = bytes.fromhex(row[0])[::-1]
            assert len(raw) == 38
            packets.append((raw, i == int(n) - 1))
        for _ in range(int(ranks)):
            next(rows)
        yield packets
    assert next(rows, None) is None


def pack(raw, batch_last):
    return [Word(raw[i:i+8].ljust(8, b"\x00"), (1 << len(raw[i:i+8])) - 1,
                 i + 8 >= len(raw), batch_last and i + 8 >= len(raw))
            for i in range(0, len(raw), 8)]


def reference(packet):
    assert packet and packet[-1].last and not any(w.last for w in packet[:-1])
    raw = b"".join(w.data for w in packet)[:38].ljust(38, b"\x00")
    sequence, _, _, _, instrument, kind, side = struct.unpack("<QQqqIBB", raw)
    malformed = (len(packet) != 5 or any(
        w.keep != (0x3f if i == 4 and w.last else 0xff) or (w.batch_last and not w.last)
        for i, w in enumerate(packet)) or not sequence or not instrument or not 1 <= kind <= 5 or side > 1)
    return Frame(raw, malformed, packet[-1].batch_last)


class Model:
    def __init__(self, depth):
        self.depth = depth
        self.queue = collections.deque()
        self.assembly = []
        self.pending = None
        self.closed = False
        self.peak = self.stalls = self.full_swaps = self.accepted = 0

    def tick(self, incoming, sink_ready):
        # All ready/valid decisions use the old cycle state.
        pop = bool(self.queue) and sink_ready
        fifo_ready = len(self.queue) < self.depth or pop
        transfer = self.pending is not None and fifo_ready
        ready = not self.closed and (self.pending is None or transfer)
        removed = self.queue.popleft() if pop else None
        if transfer:
            self.full_swaps += int(pop and len(self.queue) == self.depth-1)
            self.queue.append(self.pending)
            self.pending = None
        if incoming is not None:
            if ready:
                self.accepted += 1
                self.assembly.append(incoming)
                if incoming.last:
                    self.pending = reference(self.assembly)
                    self.assembly.clear()
                    self.closed = incoming.batch_last
            else:
                self.stalls += 1
        self.peak = max(self.peak, len(self.queue))
        assert len(self.queue) <= self.depth
        return ready, removed


def exercise(packets, rng, depth, stalled):
    expected = [reference(p) for p in packets]
    words = collections.deque(w for packet in packets for w in packet)
    actual = []
    model = Model(depth)
    cycles = 0
    while words or model.pending is not None or model.queue:
        cycles += 1
        # Once valid is offered, keep the exact beat until accepted.
        if cycles == 1:
            offered = None
        if offered is None and words and (not stalled or rng.randrange(4) != 0):
            offered = words[0]
        ready, output = model.tick(offered, not stalled or
                                  (cycles > 100 and rng.randrange(5) == 0))
        if offered is not None and ready:
            assert offered == words.popleft()
            offered = None
        if output is not None:
            actual.append(output)
        assert cycles < 100_000, "model deadlock"
    assert actual == expected and model.closed and not model.assembly
    assert model.tick(None, True)[0] is False
    return cycles, model


def exhaustive_ring(depth):
    """All reachable one-bit circular-FIFO states vs an abstract queue.

    This verifies the modeled pointer/count transitions, not synthesized HDL.
    Memory contents survive reset; the reference queue is cleared.
    """
    initial = (0, 0, 0, (0,) * depth, ())
    pending = collections.deque([initial])
    seen = {initial}
    edges = 0
    while pending:
        rd, wr, count, mem, ref = pending.popleft()
        assert count == len(ref) and 0 <= count <= depth
        assert rd < depth and wr < depth
        assert tuple(mem[(rd+i) % depth] for i in range(count)) == ref
        successors = [(0, 0, 0, mem, ())]
        for valid in (False, True):
            for ready in (False, True):
                for data in (0, 1):
                    pop = count != 0 and ready
                    push = valid and (count != depth or pop)
                    expected_pop = bool(ref) and ready
                    expected_push = valid and (len(ref) < depth or expected_pop)
                    assert (pop, push) == (expected_pop, expected_push)
                    stored = list(mem)
                    if push:
                        stored[wr] = data
                    nxt_ref = ref[1:] if expected_pop else ref
                    if expected_push:
                        nxt_ref += (data,)
                    nr = (rd + int(pop)) % depth
                    nw = (wr + int(push)) % depth
                    nc = count + int(push) - int(pop)
                    if count and not pop:
                        assert stored[nr] == mem[rd]
                    successors.append((nr, nw, nc, tuple(stored), nxt_ref))
        for successor in successors:
            edges += 1
            if successor not in seen:
                seen.add(successor)
                pending.append(successor)
    return len(seen), edges


def check(path):
    rng = random.Random(271828)
    batches = list(frames_from_vectors(path))
    total = stalls = swaps = invalid = peak = 0
    for depth in (2, 3, 4, 7):
        for batch in batches:
            packets = [pack(raw, last) for raw, last in batch]
            cycles, fast = exercise(packets, rng, depth, False)
            assert fast.stalls == 0
            assert cycles == 5*len(packets)+2, (cycles, len(packets))
            _, stressed = exercise(packets, rng, depth, True)
            assert stressed.peak == depth
            total += len(packets)
            stalls += stressed.stalls
            swaps += stressed.full_swaps
            peak = max(peak, stressed.peak)
            invalid += sum(reference(p).malformed for p in packets)
    states = edges = 0
    for depth in (2, 3, 4, 7):
        n, e = exhaustive_ring(depth)
        states += n
        edges += e
    print(f"PASS exhaustive one-bit ring model: {states} reachable states, {edges} transitions")
    raw, _ = batches[0][0]
    normal = pack(raw, False)
    variants = [
        [Word(normal[0].data, 0x01, True, False)],  # early last
        [*normal[:4], Word(normal[4].data, 0xff, True, False)],  # bad final keep
        [*normal[:2], Word(normal[2].data, 0x7f, False, False), *normal[3:]],  # bad interior keep
        [*normal[:4], Word(normal[4].data, 0xff, False, False),
         Word(b"\xff"*8, 0x01, True, False)],  # oversized
        [Word(normal[0].data, 0xff, False, True), *normal[1:]],  # batch marker not on last
    ]
    assert all(reference(p).malformed for p in variants)
    _, malformed_model = exercise([*variants, pack(raw, True)], rng, 3, True)
    assert malformed_model.closed
    assert stalls and swaps
    print(f"PASS transport contract model: {total} packets across 4 depths, {invalid} malformed "
          f"encoded packets, {stalls} stalled cycles, {swaps} full simultaneous pop/push, peak={peak}")
    print("PASS 5 beats/frame, exact byte assembly, 5 malformed framing variants, batch boundary")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("vectors", type=Path)
    check(parser.parse_args().vectors)
