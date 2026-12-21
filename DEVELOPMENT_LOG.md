# Development log

## 2026-12-16 — Baseline and M1 lifecycle slice

- Baseline was a header-only book/text replay. `HEAD` deleted `exchange_test.cpp` while CMake still required it; default local Clang lacked Windows SDK link libraries.
- Added order type, time-in-force, lifecycle results, participants, risk/instrument configuration, sequencing, and self-trade policy.
- Added a fixed-width little-endian market-data codec and sequence-gap tracker.
- Restored exchange coverage and added codec/gap tests. Local verification uses installed MinGW GCC; CI remains portable Ubuntu CMake.
- Limitations: tree/list allocations remain; snapshots, journal recovery, differential model, and benchmarks are pending. No hardware or latency claims are made.

## 2026-12-16 — Deterministic recovery and differential oracle

- Added CRC32-framed fixed-size journals, strict truncation/corruption rejection, sequence-gap detection, and atomic snapshot replacement.
- Added an independent deque/linear-scan reference matcher and a fixed-seed 50,000-event differential test covering fills, resting state, and cancellation.
- Added a JSON-emitting comparison benchmark and documented tree/list, linear, flat-vector, and direct-addressed/pool trade-offs.
- Debug warnings-as-errors suite passes locally. The oracle intentionally covers limit/GTC matching; risk, STP, and special time-in-force semantics remain covered by focused tests rather than the oracle.
- CI now runs the complete suite under AddressSanitizer and UndefinedBehaviorSanitizer in addition to Debug/Release builds.

## 2026-12-16 — Pooled book and network simulation core

- Added a bounded direct-addressed tick ladder backed by contiguous intrusive FIFO nodes. It performs no order-node allocations after construction and fails explicitly at capacity.
- Differentially checked 15,000 seeded limit/GTC events and cancellations against the independent reference book, including pool exhaustion.
- Began M2 with an integer-nanosecond deterministic scheduler and unidirectional serialized link with finite byte buffering, FIFO tail drop, propagation, queue occupancy, utilization inputs, and packet/drop counters.
- Analytically checked two 100-byte packets at 1 Gb/s plus 50 ns propagation: deliveries occur at 850 ns and 1650 ns. This is a model validation, not physical hardware measurement.

## 2026-12-16 — Leaf–spine forwarding and ECMP

- Added typed packets, stable flow hashing, configurable leaf/spine/host counts, directed uplinks/downlinks, switch-processing delay, per-hop traces, and aggregate delivery/drop counters.
- Analytically validated a two-link store-and-forward path: a 100-byte packet on 1 Gb/s links with 50 ns propagation and three 10 ns processing stages arrives at 1730 ns.
- Added a synchronized same-flow microburst regression: a 250-byte uplink buffer accepts two 100-byte packets and tail-drops the third, recording 200-byte peak occupancy.
- Limitations remain explicit: FIFO tail drop only, static ECMP, no endpoint links, multicast, cut-through, or transport feedback yet.

## 2026-12-16 — Queue disciplines, cut-through, and traffic generators

- Refactored links into deterministic output servers supporting FIFO and non-preemptive strict-priority selection with stable tie-breaking.
- Added parameterized cut-through prefix delivery while retaining output occupancy through full-frame serialization; documented this as a packet-level approximation.
- Added finite synchronized incast and periodic background generators with explicit workload parameters.
- Regression tests cover non-preemptive priority ordering, a 64-byte cut-through prefix, unchanged store-and-forward analytical timings, and five generated packets delivered through a roomy fabric.

## 2026-12-16 — Multicast, transport abstractions, and topology configuration

- Added strict topology configuration parsing plus a checked-in leaf–spine baseline scenario.
- Added one-shot UDP, source-replicated multicast, fixed-RTO stop-and-wait TCP-like ARQ, and receiver-credit-limited RDMA-inspired message delivery.
- Tests cover multicast fan-out, credit exhaustion/return, data/ACK completion, and bounded retransmission failure when every frame exceeds the configured buffer.
- These are explicitly simplified experimental models: no TCP window/congestion control, switch multicast replication, RDMA loss recovery, PFC, or ECN is claimed.

## 2026-12-16 — Milestone 3 opportunity prioritization

- Added sequence-validated per-venue/instrument top-of-book state with mandatory snapshot recovery after a gap.
- Added cross-venue opportunity generation constrained by displayed liquidity, fixed per-unit fees, long/short position headroom, per-order limits, stale quotes, and execution latency.
- Added configurable fixed-point scoring with portable saturating arithmetic, saturation reporting, expiry/completion timestamps, deterministic tie-breaking, and bounded top-K heap selection.
- Added an independent full-sort/long-double reference and 500 seeded randomized differential scenarios plus focused malformed quote, gap, recovery, staleness, position, tie, fee, latency, and saturation cases.
- Added a JSON CPU comparison benchmark. A local Release run over 32 venues, four instruments, 200 iterations, and top-K 16 produced matching checksums; timing is environment-specific and is not a hardware claim.
- Milestone 3 is complete under the documented simulation semantics. Opportunities are simulated signals, not claims of executable profit.

## 2026-12-17 — Milestone 4 FPGA datapath

- Added a byte-stream decoder for the C++ codec's fixed 38-byte little-endian frame, including output backpressure, field validation, and counters.
- Added the elastic signed saturating score pipeline and a bounded parameterized top-K insertion selector with the CPU ranking tie order.
- Icarus simulations cover 2,048 seeded scorer vectors with randomized backpressure, decoder framing/stalls/malformed fields, and top-K replacement and ties. Generic Yosys structural checks pass for each module.
- These results establish behavioral simulation and synthesizable structure only. No device mapping, resource use, frequency, physical latency, or timing closure is claimed.

## 2026-12-17 — Milestone 5 CPU/RTL differential verification

- Added a C++ generator using production `trading::Arithmetic` to emit 512 deterministic 64-bit score vectors, including signed saturation boundaries.
- Added Icarus and Verilator/cocotb consumers that compare scores, saturation flags, payload fields, and IDs under deterministic randomized backpressure.
- Both harnesses verify asynchronous reset flushes an accepted in-flight transaction. The cocotb runner explicitly parses test XML so a failed cocotb regression fails CI.
- Reproduced CI evidence: all 512 vectors passed, Icarus observed 95 stall cycles and three saturated outputs, and cocotb reported one pass with zero failures.
- This is seeded simulation coverage, not formal equivalence, CDC analysis, device mapping, or physical timing validation.

## 2026-12-17 — Milestone 6 reproducible generic synthesis scaling

- Added a seven-configuration Yosys sweep covering scorer widths 16/32/64, top-K capacities 2/4/8, and the decoder.
- The flow records tool version, source hashes, parameters, generic cell types, wires, and memory/process counts as deterministic JSON; CI repeats the sweep and checks the committed baseline.
- Reproduced generic cell totals were 16,646/55,413/200,103 for scorer widths 16/32/64, 5,140/9,426/17,708 for K=2/4/8, and 1,665 for the decoder.
- These are technology-independent expanded Boolean/storage cells, not LUT, flip-flop, DSP, BRAM, timing, power, or physical latency measurements.

## 2026-12-17 — Milestone 7 benchmark and profiling framework

- Added a shared steady-clock harness with configurable warm-up, repeated samples, raw durations, nearest-rank p50/p90/p99, min/max/mean, checksums, and compiler/OS/thread/commit metadata.
- Reworked the order-book and opportunity benchmarks to reconstruct isolated workloads, reject optimized/reference checksum mismatches, and emit the versioned `benchmark-v1` JSON schema.
- CI runs bounded Release profiles, validates schemas and percentile ordering, and publishes a combined artifact. The reproduced 15-sample result is checked in with raw values.
- Hosted-runner batches are environment-specific and do not establish production latency, throughput, hardware performance, or statistical confidence beyond the recorded samples.

## 2026-12-18 — Milestone 8 end-to-end scenario

- Added a deterministic runner that sends six real encoded market-data messages through the leaf–spine model, sequence-validates them, reconstructs three venue books, and ranks the resulting cross-venue opportunities with the production CPU prioritizer.
- Added versioned JSON containing fabric and decoder counters, source/arrival timestamps, reconstructed books, and fully ranked opportunity fields. Built-in assertions and an independent Python artifact validator lock the core integration invariants.
- CI builds the isolated runner, validates its output, and publishes the machine-readable report as an artifact.
- The fixed single-instrument, lossless scenario does not model recovery, execution, position feedback, live protocols, synchronized clocks, or an FPGA datapath. Its integer scores and profits are simulated outputs only.

## 2026-12-18 — Milestone 9 research report

- Added a professional technical report covering motivation, related primary work, architecture, exchange/network/FPGA design, verification, experimental boundaries, reproduced results, trade-offs, limitations, and prioritized future experiments.
- Bound every reported CPU p50, generic synthesis cell count, and integrated-scenario headline to checked JSON through an automated report validator.
- Checked in the deterministic scenario baseline and made CI compare regenerated output semantically before publishing it.
- The report explicitly records that congestion effects, stage attribution, precision sensitivity, hardware acceleration advantage, topology tail latency, target timing, and real profitability are not established by current evidence.

## 2026-12-20 — Controlled congestion-to-opportunity experiment

- Added three deterministic single-spine regimes using the production fabric, codec, sequence tracker, market state, and prioritizer: uncongested baseline, lossless background queueing, and finite-buffer overload.
- Baseline quote p99 was 2,158 simulated ns with three opportunities. Lossless queueing raised p99 to 11,486 simulated ns and crossed the 3,000 ns stale threshold, leaving zero opportunities despite three valid books. Overload dropped six packets, left one valid book, and produced no cross-venue opportunity.
- CI validates the generated schema and relations, compares it with checked JSON, and publishes it with the scenario artifact. The research report now answers the congestion question only for this fixed model.
- The experiment has at most six quote samples per regime and does not establish physical-network behavior, production tails, or general sensitivity across workloads and topologies.

## 2026-12-20 — Stage-level simulated-time attribution

- Added checked attribution across source-to-ingress, ingress-to-spine, spine-to-egress, egress-to-destination, synchronization wait, and total source-to-decision intervals for the six-packet integrated scenario.
- Observed p99 intervals were 10, 658, 772, 10, 912, and 1,650 simulated ns respectively. Venue books became ready at 1,346, 1,142, and 1,650 ns.
- Decode, reconstruction, and ranking are explicitly labeled zero-duration model callbacks; CPU benchmark time is not mixed into the simulator clock. Documentation also warns that per-stage percentiles are not additive.
- Current trace points combine spine processing with downlink service, and six packets in one topology cannot establish general or physical latency dominance.

## 2026-12-20 — Fixed-point ranking sensitivity

- Added a deterministic 256-batch experiment comparing signed 16/32/64-bit stage-saturating scorer arithmetic with an unsaturated signed 128-bit oracle over 8,192 candidates.
- Sixteen-bit arithmetic saturated every candidate and achieved 0.499661 pairwise concordance; 32-bit arithmetic saturated 5.1514% and achieved 0.998519 concordance; 64-bit arithmetic exactly matched the oracle.
- CI regenerates, validates, semantically compares, and publishes the JSON evidence; the research report is mechanically bound to its concordance values.
- The synthetic workload tests representable range under the implemented integer-scale contract. It does not establish fractional Q-format error, production suitability, hardware timing, or trading profitability.

## 2026-12-20 — Target-specific ECP5 implementation

- Added an implementation harness that preserves dynamic 32-bit scorer operands and weights while reducing external I/O, plus a deterministic Yosys/nextpnr flow for LFE5U-85F-CABGA381 speed grade 6.
- Seed 1 routed with 3,059 logic cells, 163 flip-flops, 28 18×18 multipliers, no block RAM, and 36 I/O cells. It met the declared 5 MHz constraint with a nextpnr estimate of 12.868 MHz.
- A preliminary 50 MHz constraint failed, exposing the entire score expression as one long combinational stage. Further arithmetic pipelining is required rather than presenting the elastic input/output registers as a high-frequency pipeline.
- CI regenerates and validates a versioned report. The result is open-tool estimation for an unconstrained implementation harness, not vendor sign-off, a board test, power analysis, or measured hardware latency.

## 2026-12-20 — Elastic arithmetic pipeline comparison

- Added a six-register scorer that preserves the production operation order and saturation flags while propagating readiness independently through every occupied stage.
- The same 512 CPU-generated vectors pass both architectures under deterministic randomized backpressure, including reset flushing and three saturation cases.
- On the seed-1 ECP5-85 open flow, the deeper pipeline raised the nextpnr estimate from 12.868 to 38.258 MHz (2.97×), retained initiation interval one, and increased latency from two to six cycles and flip-flops from 163 to 643. Logic cells fell from 3,059 to 2,820; both use 28 multipliers.
- The pipelined design met 30 MHz but failed 50 MHz. Results remain unconstrained-wrapper, single-seed tool estimates rather than vendor sign-off or physical measurements.

## 2026-12-20 — Factorial network tail-latency experiment

- Added an explicit ECMP seed to fabric configuration and a 128-case full-factorial sweep across spine count, bandwidth, buffer, background burst, queue discipline, switching model, and seed.
- Strict priority reduced delivered-quote p99 from 37,806 to 9,134 simulated ns and increased opportunity survival from 62.5% to 75% of cases without changing marginal loss.
- Tenfold bandwidth reduced p99 from 37,806 to 3,851 ns; two spines reduced it to 25,314 ns. The two ECMP seeds had identical marginal results in this balanced grid.
- A 512-byte buffer's apparent 2,158 ns p99 is censored by 41.67% quote loss. Documentation and machine validation require drop and opportunity rates beside delivered-packet latency.

## Execution feedback integration

- Added a reusable execution tracker that rejects duplicate acknowledgements, pre-acknowledgement fills, overfills, and position overflow while recording deterministic position transitions.
- The end-to-end runner now submits the top opportunity's buy and sell IOC legs to real exchange books. Two requests, two acknowledgements, and two fills traverse the same leaf-spine fabric as market data.
- Both ten-unit legs fill: position moves from 4 to 14 on the buy feedback and returns to 4 on the sell feedback. The second fill arrives at 4,286 simulated ns, leaving 534 ns of interim directional exposure.
- This deterministic happy path has fixed liquidity and no rejection, partial fill, cancel/replace, hedge policy, adverse selection, or recovery from a lost execution message.

## Partial-fill leg risk

- Added deterministic partial-fill and rejected-sell schedules, each evaluated with cancel-only and residual-hedge policies through real books and the leaf-spine fabric.
- A reusable residual-order function derives hedge side and quantity from initial versus fill-driven current position with checked arithmetic.
- The partial hedge neutralizes six units after 2,686 ns of exposure and pays 30 units of slippage; full sell rejection requires a ten-unit hedge, 2,174 ns of exposure, and 50 units of slippage.
- Cancel-only retains positions 10 and 14 respectively. Its negative cash balance is not reported as profit because the residual inventory has no marked valuation.
- The experiment does not cover hedge rejection, execution-message loss, dynamic prices, queue position, market impact, or recovery retries.

## Bounded execution recovery

- Added feedback message-ID deduplication plus a four-case recovery experiment over the production fabric: lost-then-recovered feedback, duplicate feedback, rejected primary hedge with fallback, and total feedback loss.
- Venue-side client-order journaling makes retries idempotent. Two requests after initial feedback loss cause one venue execution, while duplicate ACK/fill pairs produce one position update and two duplicate suppressions.
- A rejected hedge falls back to a second venue and reconciles position. Three fully lost response attempts exhaust the configured bound without executing more than once.
- Exhaustion exposes state uncertainty rather than hiding it: the strategy observes position 14 while the venue's executed truth is 4. Blind additional hedging would risk reversing exposure.
- Loss is injected after fabric delivery. Durable sessions, crash/restart recovery, real gap requests, cancel-on-disconnect, and operator workflows remain out of scope.

## Execution-session restart replay

- Added fixed 54-byte little-endian execution-feedback records with monotonic sequence numbers, message IDs, and per-record CRC32.
- Complete two-record replay reconstructs position 4 after restart. Replaying a persisted ACK and then receiving the missing fill tail reaches the same state and next sequence 3.
- A sequence gap freezes application at position 14 with next sequence 2; CRC corruption prevents any replay. Both cases transition through uncertain to explicit operator-escalated state.
- The current durable representation is an in-memory byte vector. It does not claim fsync, atomic replacement, segment rotation, schema migration, multi-process coordination, or actual alert delivery.
