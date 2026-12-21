# Engineering roadmap

Milestones are complete only with implementation, integration, tests, measurements, documentation, and known limitations.

## M1 — Exchange and market data (in progress)

- [x] Price-time book, indexed cancel/amend, partial fills, multi-instrument replay
- [x] Limit/market and GTC/IOC/FOK semantics
- [x] Tick/lot/notional/quantity validation and self-trade prevention
- [x] Exchange sequencing, endian-defined binary codec, sequence-gap tracking
- [x] Transactional snapshots/reconstruction and checksummed deterministic binary journal
- [x] Independent O(n) reference book and 50,000-event seeded differential test
- [x] Reproducible tree/list versus linear-reference benchmark and design comparison
- [x] Bounded intrusive pool/direct-addressed book with seeded differential testing
- [ ] Venue abstraction and hierarchical best-price bitmap experiment

## M2–M9

- [ ] Discrete-event leaf-spine network simulator and analytical validation (packets, ECMP, queues, switching modes, traces, buffers, workloads, source-replicated multicast, simplified transports, strict topology configuration, counters, and analytical tests complete)
- [x] Multi-venue fixed-point opportunity scoring, independent reference and bounded-heap optimized CPU
- [x] Synthesizable streaming SystemVerilog decoder, saturating scoring pipeline, and deterministic parameterized top-K selector
- [x] Verilator/cocotb CPU/RTL differential, in-flight reset and randomized backpressure verification
- [x] Reproducible Yosys generic synthesis and parameterized resource-scaling reports
- [x] Benchmark/profiling framework with warm-up, raw samples, percentiles, checksums, and environment metadata
- [x] End-to-end scenario runner and machine-readable outputs
- [x] Research report using reproduced measurements only

Next: deepen the platform with controlled congestion/opportunity experiments, stage-level latency attribution, fixed-point ranking-sensitivity analysis, and target-specific FPGA implementation where supported.

## Post-roadmap research

- [x] Controlled congestion-to-opportunity experiment with checked JSON evidence
- [x] Stage-level end-to-end latency attribution
- [x] Fixed-point width and ranking-sensitivity analysis against a wider exact oracle
- [x] Target-specific ECP5-85 synthesis, place-and-route, resource, and timing estimate
- [x] Six-register elastic scoring pipeline with CPU differential and routed architecture comparison
- [x] 128-case factorial topology, queue, switching, load, buffer, bandwidth, and ECMP experiment
- [x] Simulated order submission, exchange acknowledgements, fills, and position feedback
- [x] Partial-fill and rejected-leg experiment with cancel-only and residual-hedge policies
- [x] Hedge rejection, feedback loss/duplication, idempotent retry, and bounded recovery
- [x] Checksummed execution-session sequencing, restart replay, and operator escalation

Next: implement atomic on-disk journal persistence, crash injection, and restart durability tests.
