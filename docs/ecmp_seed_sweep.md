# ECMP seed sensitivity under burst congestion

The original factorial experiment uses two hash seeds. This follow-up holds
the workload constant while varying 64 deterministic ECMP seeds (0–63),
four spine counts (1, 2, 4, 8), two link buffer capacities (2,048 and 65,536
bytes) and two background flow counts (4 and 64), for 1,024 cases.

Each case uses a 3-leaf, 2-host-per-leaf topology, 10 Gbit/s links, 50 ns
propagation and 10 ns switch processing, FIFO and store-and-forward. A
simultaneous 64-packet burst of 512-byte packets sends from host 0 to host 5.
Four flows means 16 packets per flow; 64 flows means one packet per flow.
Six 38-byte quote messages follow from hosts 0, 1 and 2 at 0, 100 and
200 ns respectively. The experiment uses a fixed absolute deadline of
8,000 ns and a 10,000 ns staleness limit. Late quotes are included in
delivered-packet latency distributions but excluded from deadline
reconstruction and ranking. Dropped quotes have no latency sample.

## Reproduce

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target ecmp_seed_sweep
./build/ecmp_seed_sweep --verify > ecmp_seed_sweep_raw.jsonl
python3 experiments/analyze_ecmp_seed_sweep.py < ecmp_seed_sweep_raw.jsonl > ecmp_seed_sweep.json
```

The checked report is `experiments/reports/ecmp_seed_sweep.json`. CI
regenerates raw traces twice (byte-for-byte comparison) and checks the
summary. Each case verifies the selected spine against actual packet
traces, per-path uplink/downlink packet conservation, link queue bounds,
complete delivery with the large buffer, and quote/accounting bounds.
Verification also runs 256 isolated packets (all spine counts and seeds)
against the exact 192 ns analytical latency. The Python analyzer checks
all 1,024 factor combinations, reconstructs deadline quote pairs from
raw timestamps, checks opportunity counts, and verifies that one-spine
results cannot depend on ECMP seed.

## Observed simulated results

For the eight-spine, 65,536-byte buffer comparison across 64 seeds:

| Background flows | p95 maximum background packets on one spine | Delivered-quote p99 (ns) | Quotes by deadline (of 384) | Seeds preserving all 3 opportunities |
|---|---:|---:|---:|---:|
| 4 | 32 | 13,691 | 374 | 59 |
| 64 | 13 | 5,801 | 384 | 64 |

The p95 path-load measure is a percentile over per-seed maxima;
quote p99 is pooled over delivered quotes and uses nearest rank.
At eight spines with a 2,048-byte buffer, 64 flows have 2,310 total
packet drops across seeds and only 138 on-time quotes; 4 flows have
3,298 drops but 270 on-time quotes. Loss and quote survival are not
interchangeable: a concentrated burst can leave unoccupied paths for
quotes, and delivered-only tails can look artificially short under loss.

These are deterministic simulation results for a constructed workload,
not physical switch/FPGA measurements, statistical confidence intervals,
or evidence of executable trading profit. The model omits host link
serialization, adaptive routing, and real switch implementation effects.
