# Development log

## 2026-12-16 — Baseline and M1 lifecycle slice

- Baseline was a header-only book/text replay. `HEAD` deleted `exchange_test.cpp` while CMake still required it; default local Clang lacked Windows SDK link libraries.
- Added order type, time-in-force, lifecycle results, participants, risk/instrument configuration, sequencing, and self-trade policy.
- Added a fixed-width little-endian market-data codec and sequence-gap tracker.
- Restored exchange coverage and added codec/gap tests. Local verification uses installed MinGW GCC; CI remains portable Ubuntu CMake.
- Limitations: tree/list allocations remain; snapshots, journal recovery, differential model, and benchmarks are pending. No hardware or latency claims are made.
