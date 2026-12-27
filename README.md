# FPGA Trading Infrastructure
Independent research prototype; not affiliated with Optiver.

## Exchange replay
Build with CMake and a C++20 compiler:
```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
printf 'ADD A 1 S 100 10\nADD A 2 B 101 5\n' | build/exchange_replay
```
Output columns: input line, maker ID, taker ID, execution price, quantity.

Commands: ADD symbol id B|S price qty; AMEND symbol id price qty; CANCEL symbol id.
IDs must increase per instrument for new orders. Prices and quantities are positive integer ticks/lots. Same-price size reductions preserve priority; increases and price changes lose priority. Executions occur at resting prices. The simulator is single-threaded and stops on malformed input.

The order book uses ordered price levels, linked FIFO queues, a live-ID hash index, and a historical ID set. It supports limit and market orders, GTC/IOC/FOK, partial fills, tick/lot/notional validation, configurable self-trade prevention, lifecycle results, and exchange sequence numbers. Cancellation is expected constant-time lookup plus logarithmic level lookup. It is a correctness-oriented baseline, not an allocation-free low-latency implementation.

`market_data/binary_codec.hpp` defines a fixed 38-byte little-endian wire message and strict decoder plus sequence-gap tracking. This format is deliberately version-zero and local to the simulator; it is not presented as an exchange protocol.

The market-data layer also includes CRC32-framed journals and transactional snapshot recovery. A deliberately simple O(n) reference matcher validates the optimized book with a deterministic 50,000-event randomized differential test. Data-structure analysis is in `docs/order_book_design.md`.

The allocation experiment adds a bounded intrusive-node pool with a direct-addressed tick ladder. Milestone 2 has begun with a deterministic integer-time event scheduler and analytically checked serialized finite-buffer link; see `docs/network_model.md` for exact semantics and limitations.

The network simulator now includes typed packets, stable per-flow ECMP, a configurable store-and-forward leaf–spine fabric, per-hop timestamps, link/fabric counters, and deterministic microburst drops.

Output links support FIFO or non-preemptive strict priority and store-and-forward or parameterized cut-through timing. Deterministic incast and finite periodic background generators support controlled congestion experiments.

The network layer also provides strict topology configuration, source-replicated multicast, one-shot UDP, fixed-RTO stop-and-wait reliability, and credit-limited RDMA-inspired messages. These are documented experimental abstractions, not protocol-compliant TCP/RDMA implementations.

## Opportunity prioritization

Milestone 3 provides sequence-validated multi-venue books, fixed-point arbitrage detection, fee/liquidity/inventory/staleness/latency constraints, saturating configurable scoring, deterministic top-K ranking, an independent reference implementation, randomized differential testing, and a JSON benchmark. See `docs/opportunity_prioritization.md`. Reported opportunities are simulated and are not representations of executable trading profit.

## FPGA datapath

Milestone 4 provides synthesizable SystemVerilog blocks for the 38-byte little-endian message decoder, elastic saturating opportunity scorer, and parameterized deterministic top-K selection. CI simulates each block with Icarus and runs generic Yosys structural checks. See `docs/fpga_architecture.md` and `docs/rtl_verification.md`. These checks do not establish device timing or resource utilization.

Milestone 5 adds generated 64-bit CPU/RTL scoring vectors consumed by independent Icarus and Verilator/cocotb harnesses with saturation cases, randomized backpressure, metadata checks, and an in-flight asynchronous-reset flush test.

Milestone 6 adds a reproducible Yosys generic-cell scaling sweep for scorer widths, top-K capacities, and the decoder. The checked machine-readable report and limitations are documented in `docs/yosys_resource_scaling.md`; these are not device utilization or timing results.

Milestone 7 provides a shared CPU profiling harness with warm-up, raw sample distributions, p50/p90/p99, correctness checksums, and environment metadata. CI publishes validated JSON; the reproduced baseline and limitations are in `docs/benchmark_methodology.md`.

Milestone 8 composes the binary market-data codec and sequencing, leaf–spine delivery, venue books, and CPU opportunity ranking in a deterministic scenario. CI validates and publishes its versioned JSON output; see `docs/end_to_end_scenario.md`.

Milestone 9 consolidates architecture, verification, reproduced measurements, research questions, limitations, and primary references in `research/technical_report.md`. A validator binds its quantitative tables to the checked benchmark, synthesis, and scenario evidence.

Post-roadmap research begins with a checked congestion-to-opportunity experiment that separates lossless queue-induced staleness from finite-buffer quote loss; see `docs/congestion_opportunity_experiment.md`.

Stage attribution derives per-interval simulated-time distributions from actual packet traces and keeps zero-time software model semantics separate from CPU wall-clock profiles; see `docs/stage_latency_attribution.md`.

The fixed-point sensitivity experiment compares the scorer's 16/32/64-bit stage-saturating arithmetic with an unsaturated 128-bit oracle and measures ranking disagreement; see `docs/fixed_point_sensitivity.md`.

A named-device flow compares the original two-register scorer with a six-register elastic arithmetic pipeline on an ECP5-85. Both are CPU-differentially verified; routed timing and resource estimates remain explicitly separate from hardware measurement. See `docs/ecp5_place_route.md`.

A 128-case full-factorial network experiment measures delivered-quote tails, drops, and opportunity survival across topology, bandwidth, buffers, load, queue discipline, switching mode, and ECMP seed; see `docs/network_factorial_experiment.md`. A separate 1,024-case ECMP seed sweep measures path imbalance, delivered quote latency and fixed-deadline opportunity survival across 64 seeds; see `docs/ecmp_seed_sweep.md`.

The wide 64-bit ranker now has an opt-in dual-clock receive interface with a Gray-pointer FIFO, synchronized reset release and start-of-packet recovery. See `docs/cdc_streaming_ranker.md` for the transport contract, verification and physical CDC limitations.

Dual-clock performance and ECP5 timing are characterized with handshake-level timestamp samples across FIFO depths and clock ratios and two independently constrained placement seeds; see `docs/cdc_timing_and_latency.md`. The estimates do not establish physical CDC sign-off.

The six-stage scorer has an optimized inventory-risk path using stage-0 absolute-value retiming and sign-extension overflow detection. See `docs/score_pipeline_optimization.md` for exact arithmetic semantics, formal/differential verification and matched two-seed ECP5 timing comparison.

The opt-in twelve-stage DSP partial-product scorer separates products and clamps; see `docs/score_split_products.md` for its latency/area trade-offs.

The build-selectable parallel top-K selector performs local slot insertion without a global index while preserving the exact ordering, batch behavior and one-input-per-cycle contract. See `docs/topk_parallel.md` for oracle verification, formal checks and ECP5 experiments.

A build-selectable registered-ready rank boundary cuts the sink-to-source combinational backpressure path at the cost of one scoring cycle and two outstanding credits. See `docs/registered_ready_boundary.md` for the FIFO contract, proof, integration and timing experiment.

See `ROADMAP.md` for evidence-based status and `DEVELOPMENT_LOG.md` for reproduced build details and limitations.

## Next milestones
The integrated scenario submits both legs of its best opportunity to real exchange books, returns separate acknowledgements and fills through the fabric, and feeds fill-driven positions back into market state. Checked experiments cover partial fills, rejected legs, residual hedging, lost or duplicated feedback, idempotent retry, bounded recovery, checksummed session replay, restart tail recovery, and fail-closed operator escalation. The execution journal now supports durable snapshots and bounded append-only recovery; see `docs/incremental_journal.md`. Explicit venue/instrument routing drives the end-to-end scenario; see `docs/venue_router.md`. Next, migrate the remaining execution experiments to the venue router and deepen recovery integration. No physical FPGA performance claims are made without device measurements.
