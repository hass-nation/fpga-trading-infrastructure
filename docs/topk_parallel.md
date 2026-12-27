# Parallel top-K insertion (milestone 16)

The original indexed selector remains the default. To select the opt-in
alternative in a serial, wide or CDC ranker build, **replace**
`fpga/rtl/top_k_selector.sv` in the source list with
`fpga/rtl/top_k_parallel.sv` and set the compile-time define
`FPGA_PARALLEL_TOPK` (`-DFPGA_PARALLEL_TOPK` for Icarus/Yosys). Do not compile
both implementations with this define: the alternative exposes the original
module name/ABI in that build. For direct comparison without the define, it
has the distinct name `top_k_parallel`. This build choice is independent of
the six-/twelve-stage scorer parameter. It keeps the legacy core and
all transport wrappers source-identical, avoiding unrelated placement
regressions in previous scoring benchmarks. The alternative
does not add pipeline latency or accept bubbles: it accepts one candidate every
clock, including back-to-back updates to the same rank.

## Ordering and slot-local update

Normalize the candidate into a fixed-width unsigned ordering key: invert the
sign bit of score, net profit and quantity (signed descending order), then
invert buy venue, sell venue and instrument+sequence (unsigned ascending
order). Concatenate in that priority order. Each slot stores only the
normalized key; decoding restores all payload bits exactly. A strict
unsigned comparison preserves older equal keys. The sequence packed by the
rank core remains the last tie-break within an instrument.

A key comparator divides the full key into 16-bit groups and compares
groups in parallel. A group can decide greater-than only if every
more-significant group is equal. Zero padding handles nonmultiple widths.
Occupied slots form a sorted prefix. An empty slot or a slot outranked by
the candidate is eligible, so eligibility is a suffix:

- The first eligible slot captures the new candidate.
- A subsequent eligible slot captures its *old* predecessor only if the
  predecessor was occupied.
- Other slots hold. This uses each slot's comparison and its immediate
  predecessor, not a dynamic insertion index or a global priority encoder.

The occupancy bit per slot, narrow count, and counters clear on reset or
batch clear; clear has priority over input. Exactly as in the legacy
selector, discarded_count increments on every accepted candidate when
already full (including when an existing candidate is evicted). Invalid
result indices return zero and invalid; K=1 is supported by the standalone
parallel selector (integrated rankers retain their existing K>=2 contract).

## Verification

- Six independent stable-sort oracle configurations, 2,048 cycles each,
  K=1/2/3/4/8/16; even and odd widths, 96-bit IDs, all six comparison fields
  plus complete equality. Every result index, output, and counter is checked
  after every cycle, including bubbles, reset and simultaneous clear/input.
  The old RTL runs alongside for K>=2.
- Symbolic comparator equivalence on key widths 5, 17, 96 and 384; bounded
  actual selector miter at small widths and K=2/3. These are bounded proofs
  for the full selector, not induction.
- Serial, wide, and CDC CPU/RTL differential tests; CDC at two clock ratios
  for each scorer mode including malformed packets, reset and stalls.
- Baseline versus parallel latency matrices at the same clocks and source
  must have 4,608 byte-identical per-frame timestamp rows, for each scorer
  mode (9,216 compared frames). No timing difference or throughput gain
  at equal clocks is claimed unless measured.

## ECP5 experiment

The dedicated 32-bit K=4 selector scan harness uses 96-bit instrument/sequence
and 32-bit venues padded to 96 bits, matching the integrated rank core.
Both modes route at 30 MHz with seeds 1 and 2. Its gate requires an improvement
in both matched seeds and at least 10% geometric-mean rank Fmax improvement.
The integrated CDC harness then compares the legacy and parallel selectors
with both scorer choices; every route must meet its original rank/RX clocks
and Gray-route audit. Standalone speed does not guarantee whole-ranker speed:
integrated comparisons report timing and resources, including unchanged or
worse Fmax if a different critical path dominates. Prior score comparison
gates are retained with source-identical legacy elaborations. All route and
latency reports identify both experiment sources and the actual selected
compile source list/define. All figures are routed estimates with unconstrained I/O,
not physical device performance or CDC sign-off.

CI artifacts retain oracle coverage, SAT report, differential logs, both
latency comparison reports, standalone and integrated raw route reports.
