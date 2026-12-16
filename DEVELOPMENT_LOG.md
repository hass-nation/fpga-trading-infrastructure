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
