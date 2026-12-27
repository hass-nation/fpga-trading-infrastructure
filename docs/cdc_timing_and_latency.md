# Dual-clock timing and latency characterization

This milestone extends the CDC packet ranker with two independent reproducible
measurements: **digital RTL latency** and **target-specific routed estimates**.
Neither is a measurement on an actual trading device. Previous interfaces and
batch semantics are unchanged; Gray register names are kept for auditability.

## Saturated-source characterization

`cdc_latency_tb` supplies 256 valid five-beat frames per case with no artificial
bubble between receive handshakes. Every frame has an independently generated
sequence, eligible descriptor and analytically known score (`sequence+99`).
The monitor checks all joins, score outputs, final top-four ranks, flags, word
counts, reset/framing counters and batch completion before publishing samples.

The matrix crosses CDC FIFO depths 2, 8 and 16 with receive periods 25, 50 and
100 ns against the 50 ns rank clock (phase offset 7 ns), and two profiles:

- `continuous`: always-ready ranking and result sinks; no intentional descriptor
  pauses. RX is saturated subject to backpressure.
- `stressed`: fixed 65-rank-cycle descriptor gaps every 16 frames, a periodic
  ranking pause (100 of each 180 rank cycles) and bursty result readiness.

Each case has four timestamps per frame (accepted SOP, last RX beat, descriptor
join, internal top-K candidate acceptance), plus batch start and first/last
result handshakes. These are recorded on **actual handshake edges** in simulated
picoseconds. Per-frame rank events are not external order transmissions, and
batch results are emitted only after all candidates finish. 18 cases give 4,608
checked frames. The analyzer independently validates sample order, nonzero and
physically possible local-cycle intervals, conservation and stall coverage;
missing or malformed samples fail CI. It calculates nearest-rank p50/p95/p99
and min/max for SOP-to-last, last RX-to-join, join-to-rank and SOP-to-rank.

The steady join rate is `(N-1)/(last_join-first_join)`, while the full-batch
rate is `N/(last_result-batch_start)`, with times in seconds. The ideal
word-limited ceiling is `1/(5*max(rx_period,rank_period))`, not a measured rate.
Report both rates and efficiencies because startup/drain, finite FIFO flag
pessimism, mismatched clocks and host/ranker pauses affect service. The analyzer
rejects impossible rates, allowing a small finite-window tolerance for steady
join cadence. Unit tests use synthetic **non-measurement** fixtures to test
schema validation, time ordering, percentile math and negative cases.

## Timing implementation

`ecp5_cdc_ranker_target` has independent source and rank scan chains clocked
locally. All DUT data/control inputs and results are externally controllable or
observable through those chains, without using an unsafe cross-clock scan bus.
This is a narrow-pin timing harness, not a production board interface. External
scan controls are assumed domain-synchronous. The software uses two explicit
nextpnr `ctx.addClock` constraints via `--pre-pack`; see the [nextpnr clock
constraint guide](https://github.com/YosysHQ/nextpnr/blob/main/docs/constraints.md).
The ECP5-85F CABGA381 speed grade 6 target is routed with 40 MHz receive clock,
20 MHz rank clock, and seeds 1 and 2 as independent CI jobs. Both routed clocks
must appear with the correct constraint and each must meet its target.

The audit uses Yosys's mapped netlist to locate the four bits of *each* Gray
pointer and the corresponding two registered synchronizer stages. It verifies
clock ownership, direct register connectivity and no first-stage fanout other
than the matching second stage. Every source-to-stage1 and stage1-to-stage2
interconnect is then matched by exact cell endpoints in nextpnr's routed SDF.
For each bus it reports the maximum interconnect delay, spread (max minus min),
and maximum interstage delay. The route-only check requires source delay and
spread below the source period and interstage delay below the destination
period. Missing endpoints, ambiguous endpoints, clock mismatch or missed
budget fail CI. Raw nextpnr reports and source hashes are retained with the
summary. No constraint is silently inferred from just a global default clock.

**Scope:** this is a post-route, route-only Gray-bus skew/delay audit, not an
enforced per-path skew constraint or complete CDC sign-off. It does not include
clock-to-Q, setup/hold, clock distribution skew, metastability/MTBF, reset
recovery/removal, board pin timing or silicon variation. Even if both seeds meet
target, board-specific constraints and physical validation are still required.
Timing and resource estimates include scan registers, so do not compare them
as bare-core area. No bitstream is loaded onto a device.

## Reproduce and retrieve

From the repo root with Icarus/ Yosys/ nextpnr-ecp5 installed:

```sh
python3 fpga/tools/test_cdc_measurement.py
python3 fpga/tools/benchmark_cdc_latency.py --output cdc_latency.json --samples cdc_latency_samples.csv
python3 fpga/tools/ecp5_cdc_place_route.py --seed 1 --output cdc_timing_1.json --raw-report cdc_pnr_raw_1.json
python3 fpga/tools/ecp5_cdc_place_route.py --seed 2 --output cdc_timing_2.json --raw-report cdc_pnr_raw_2.json
```

CI publishes `cdc-latency-results` (full sample CSV, JSON summary with source
and sample SHA-256) and `cdc-route-seed-1` / `cdc-route-seed-2` (summary and raw
nextpnr JSON). The scripts deliberately do not fabricate a checked baseline
when an implementation has not been executed. Read the artifact for actual
results; job success is required for the nominal target and route-only audit.

The later [scorer optimization](score_pipeline_optimization.md) runs a matched
reference/optimized sweep. The route jobs now publish mode-qualified artifact
names; the original Milestone 13 run remains historical timing evidence.
