# Benchmark and profiling methodology

Both CPU benchmarks use the shared `benchmark_framework.hpp` harness. Each implementation receives independent warm-up runs followed by isolated timed samples measured with `std::chrono::steady_clock`. The JSON contains every raw batch duration plus nearest-rank p50, p90, and p99, minimum, maximum, arithmetic mean, workload size, warm-up/sample counts, deterministic seed where applicable, correctness checksum, OS, compiler, C++ language level, hardware thread count, CI flag, clock name, and commit SHA.

The order-book profile reconstructs each book for every sample and submits the same seeded stream of 2,000 orders. The opportunity profile uses the same fixed 32-venue/four-instrument state and performs 20 ranking calls per sample. Optimized and reference checksums must match before either executable emits JSON. CI validates the schema and percentile ordering and publishes the combined result as `benchmark-results`.

The checked baseline was reproduced on a four-hardware-thread Linux GitHub runner with GCC 15.2.0 at commit `52ba1f6`, after two warm-ups and across 15 measured samples:

| Workload and implementation | Batch size | p50 | p90 | p99 |
|---|---:|---:|---:|---:|
| Order book optimized | 2,000 events | 324,322 ns | 337,255 ns | 345,251 ns |
| Order book reference | 2,000 events | 1,209,439 ns | 1,222,133 ns | 1,243,042 ns |
| Opportunity optimized | 20 rankings | 4,136,375 ns | 4,306,204 ns | 4,460,096 ns |
| Opportunity reference | 20 rankings | 4,135,594 ns | 4,207,760 ns | 4,508,436 ns |

The order-book result shows the expected advantage over its deliberately linear oracle for this workload. The opportunity implementations were effectively tied at this scale; the bounded heap does not demonstrate a measured advantage here.

Hosted-runner timing is noisy and is not a latency guarantee, capacity claim, or FPGA measurement. These batches include allocation and full operation/ranking work, do not pin CPU affinity or frequency, and do not measure cycles, cache misses, tail latency under load, network I/O, or production execution paths. The raw samples in `benchmarks/reports/ci_baseline.json` permit reanalysis without inferring precision beyond this environment.
