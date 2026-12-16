# Engineering roadmap

Milestones are complete only with implementation, integration, tests, measurements, documentation, and known limitations.

## M1 — Exchange and market data (in progress)

- [x] Price-time book, indexed cancel/amend, partial fills, multi-instrument replay
- [x] Limit/market and GTC/IOC/FOK semantics
- [x] Tick/lot/notional/quantity validation and self-trade prevention
- [x] Exchange sequencing, endian-defined binary codec, sequence-gap tracking
- [ ] Venue abstraction, snapshots/reconstruction, deterministic binary journal
- [ ] Independent reference book and seeded randomized differential tests
- [ ] Pool/flat versus tree/list allocation and cache benchmark

## M2–M9

- [ ] Discrete-event leaf-spine network simulator and analytical validation
- [ ] Multi-venue fixed-point opportunity scoring, reference and optimized CPU
- [ ] Synthesizable streaming SystemVerilog scoring/top-K pipeline
- [ ] Verilator/cocotb differential, reset and backpressure verification
- [ ] Reproducible Yosys synthesis and resource scaling reports
- [ ] Benchmark/profiling framework with percentiles and environment metadata
- [ ] End-to-end scenario runner and machine-readable outputs
- [ ] Research report using reproduced measurements only

Next: journal/snapshot reconstruction and a reference model, followed by seeded differential workloads.
