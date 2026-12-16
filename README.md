# FPGA Trading Infrastructure

Independent research prototype for simulated exchange-to-trader latency and hardware opportunity prioritisation. Not affiliated with Optiver.

## Build
```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Roadmap
1. Deterministic price-time matching engine and tests.
2. Binary market data and discrete-event network simulation.
3. CPU reference opportunity scoring.
4. SystemVerilog pipeline and equivalence verification.
5. Reproducible latency and synthesis benchmarks.

No measured performance claims yet. Simulated cycle counts are not physical FPGA latency.
