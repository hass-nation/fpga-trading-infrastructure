# Registered-ready rank boundary (milestone 17)

The six- and twelve-stage scorers originally pass ready combinationally
from top-K/rank_enable through every elastic register to the frame and
descriptor join. This concentrates long control routes in the integrated
ranker's admission path. The optional registered-ready build inserts a
two-entry synchronous queue at the scorer output to terminate that path.

## Queue and end-to-end contract

- The input is ready exactly when registered occupancy is below two; output
  valid is occupancy nonzero. There is no combinational path from sink
  ready to upstream ready, from producer offers to ready/valid, or from
  producer data to output. No fallthrough.
- The queue stores the complete score, WIDTH-bit signed gross-minus-fees
  (original wrap behavior), quantity, packed instrument/sequence, buy/sell
  venues and sticky saturation. Net profit is calculated before the new
  register rather than between the buffer and top-K.
- When there is one entry, simultaneous push/pop replaces the head. At
  two entries a pop shifts the tail; even if the sink drains, the upstream
  cannot push until the following clock. This removes the full-queue
  lookahead path at the cost of a one-cycle producer recovery. With
  continuous input and ready output the queue sustains II=1 after initial
  fill. It adds precisely one unstalled rank clock.
- Rank acceptance, not queue insertion, decrements outstanding candidates.
  The in-flight bound grows from 6/12 to 8/14 and is explicitly sized.
  Frame and descriptor validation, saturation telemetry, exact tie ranking,
  batch error and drain semantics remain unchanged. Reset clears occupied
  entries and counters; invalid payload bits are not observable.
- The original core and all transport wrappers are source-identical.
  `registered_rank_core.sv` is generated deterministically from
  `opportunity_rank_core.sv` with guarded transformations, not manually
  maintained as a drifting fork. CI verifies regeneration.

## Build selection

Replace `fpga/rtl/opportunity_rank_core.sv` with
`fpga/rtl/registered_rank_core.sv` and add
`fpga/rtl/registered_ready_fifo.sv` in the source list. Do **not** compile
both core implementations in one build; they expose the same module ABI.
Generate/check with:

```sh
python3 fpga/tools/generate_registered_rank_core.py
python3 fpga/tools/generate_registered_rank_core.py --check
```

The independent parallel-selector build uses `top_k_parallel.sv` instead
of `top_k_selector.sv` and `-DFPGA_PARALLEL_TOPK`. The registered-core
experiment uses that selector for both comparison modes, and tests six- and
twelve-stage scorers. Both alternatives are opt-in.

## Verification and performance objectives

- Four arbitrary-data-width deque-oracle simulations (4,096 cycles each,
  width 1/8/32/385), full/reset/hold/simultaneous push/pop, explicit toggling
  sink-ready while full and 127 consecutive steady cycles per width.
- Small-width 20-step bounded actual-RTL queue reference proofs cover
  occupancy/order, conservation and arbitrary resets. Structural proc/opt
  netlist audits verify occupancy-only ready/valid and no fallthrough.
  Integrated flattened rank-core audits require a combinational
  rank_enable-to-frame_ready/descriptor_ready dependency in both legacy
  modes, and its absence in both registered modes.
- Direct continuous rank-core joins deliberately fill all 8/14 outstanding
  credits, reset with both queue slots full, verify output II=1 after
  resumption, exact score/metadata, result hold and error-batch drain.
- CPU/RTL serial, wide and two-rate CDC differential regressions with both
  scorer modes. Two paired 18-case digital latency matrices require
  identical continuous join timestamp/rate, precisely one extra rank clock
  for all 2,304 unstalled frames per mode, and audit all stressed rows.
- Both registered ranker modes route with two matched seeds and existing
  20/40 MHz and Gray route checks. Prior six-/twelve-stage and top-K gates
  remain unchanged. Report matched Fmax/resource/critical-path changes;
  removing a combinational dependency is the structural gate, not a
  promise of Fmax improvement when another path dominates. No claims of
  physical FPGA timing, MTBF or trading returns.
