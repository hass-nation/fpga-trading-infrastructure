# Six-stage scoring pipeline retiming and saturation optimization

Milestone 13's two ECP5 route seeds identified the same intra-rank-clock
critical path: stage-0 inventory position, absolute-value calculation, signed
exposure multiplication and the stage-1 saturation flag. The new default
`pipelined_saturating_score` implements two complementary changes while
preserving the exact six-register elastic protocol and arithmetic ordering.

## Design

1. **Retiming:** `s0_position` captures the clipped absolute value for the
   optimized mode, rather than the raw signed position. In stage 1 it is used
   directly in the exposure multiplication. There is no extra pipeline
   register, source beat, or ready/valid state. The exceptional minimum signed
   position maps to the maximum signed positive value; this clamp by itself
   intentionally does *not* set the arithmetic saturation flag, matching the
   existing C++ contract.
2. **Overflow logic:** for a signed W+1-bit result, the result fits W bits
   exactly when its two highest bits agree. For a 2W-bit product, it fits iff
   bits `[2W-1:W-1]` are the sign extension of bit W-1. If not, the full
   precision sign selects MIN or MAX. This avoids the original wide signed
   magnitude comparisons against extended endpoints. The product remains
   full precision before clamping; never use a truncated sign to choose
   the endpoint.

Each multiply, add and subtraction still clamps **in the original order**.
Inventory exposure is clamped before its weight multiplication, and sticky
arithmetic saturation is accumulated even if later operations cancel a term.
No arithmetic approximation, reassociation, coefficient change, counter
semantic change, or filtering of negative operands is introduced. All original
metadata and payload registers still advance only on their local ready/valid
condition. Six cycles from accept to retire without stalls and initiation
interval 1 remain contractual. Common reset still flushes valid state/counters.

`OPTIMIZED=1` (default) compiles the retimed datapath; `OPTIMIZED=0` retains
raw position and the original signed bounds comparisons as an implementation
reference. The ranker wrappers and ECP5 target forward `OPTIMIZED_SCORE` at
elaboration; this is not a run-time mode switch or an extra multiplexor in the
optimized data plane. The historical prior reports are retained unchanged.

## Verification

- Python arbitrary-precision oracle generates 4,096 signed vectors at each of
  8, 16, 32 and 64 bits (16,384 rows). Fixed seed, edge-heavy, full-range and
  small-valued randomized vectors, explicit signed endpoint, zero, exposure
  clamp, cancellation and MIN-position cases. The generator requires positive,
  negative and fitting coverage for every arithmetic operation and MIN-position
  clamp without arithmetic saturation. Oracle JSON records per-width SHA-256
  and coverage counts.
- The SystemVerilog scoreboard drives **both** compile-time variants with the
  same handshakes and an independent expected result. It checks every output
  score, saturation flag, ID and original gross/fees/quantity, all counters,
  output stability under backpressure, consecutive input accepts and six-clock
  retire latency for the initial unstalled stream. A fully occupied pipeline
  is asynchronously reset before the measured test to verify flushing.
- Yosys SAT proves the sign-extension clamp identity symbolically at 8, 16,
  32 and 64 bits for all full-precision result bit patterns. The actual RTL
  sequential miter tests reference against optimized at widths 2 and 3 over
  ten clock steps after initialized reset. This is a **bounded small-width**
  whole-pipeline proof, not an unbounded full-width proof. Wider RTL checks
  use the independent oracle and the existing CPU/RTL and end-to-end tests.
- Existing wide, serial and asynchronous CDC regressions, including the 18-case
  digital latency matrix, are rerun unchanged against the optimized default.

## Routed comparison

The same ECP5-85F scan harness, 40 MHz RX and 20 MHz rank constraints, Yosys/
nextpnr versions and source hashes are used to route both modes in seeds 1 and
2. `--variant reference|optimized` selects only the compile-time parameter.
The `score-route-comparison` job requires four complete matching artifacts,
verifies exact clock constraints, Gray-path audits, source identity and raw
report consistency, then reports each rank-domain Fmax, RX Fmax, path launch/
capture cells, logic/routing breakdown, resource counts and paired Fmax ratios.
The engineering gate requires rank-clock improvement in **both** matched seeds
and at least 10% geometric-mean improvement. A missed goal fails the comparison
rather than being silently presented as successful optimization.

The figures are routed **estimates** including scan registers, unconstrained
external pins and two placement seeds, not deployed hardware throughput or
complete CDC sign-off. Clock-to-Q/setup/hold, board and metastability validation
remain separate requirements as documented in the prior CDC milestone.

## Reproduction

```sh
python3 fpga/tools/generate_score_optimization_vectors.py --output-dir score_optimization_vectors --report score_oracle.json
for width in 8 16 32 64; do
  iverilog -g2012 -s score_optimization_tb -Pscore_optimization_tb.W=$width -o score_optimization_tb fpga/rtl/pipelined_saturating_score.sv fpga/testbench/score_optimization_tb.sv
  vvp score_optimization_tb +vectors=score_optimization_vectors/score_w$width.txt
done
python3 fpga/tools/prove_score_optimization.py --output score_equivalence.json
```

For routed A/B results use the matrix in `.github/workflows/ci.yml`; the artifact
names are `cdc-route-reference-seed-1/2`, `cdc-route-optimized-seed-1/2`, and
`score-route-comparison`. The `score-optimization-results` artifact holds the
oracle report, RTL test log and SAT result. Actual figures must be read from
these reports; this document states the experiment, not unexecuted results.
