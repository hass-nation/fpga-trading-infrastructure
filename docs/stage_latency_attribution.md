# Stage-level simulated-time attribution

This experiment replays the lossless three-venue scenario and derives intervals only from the fabric's five recorded trace points plus the decision boundary. Every value is in the simulator clock domain.

| Observable interval | Meaning | p50 | p99 |
|---|---|---:|---:|
| Source → ingress leaf | configured ingress processing | 10 ns | 10 ns |
| Ingress leaf → spine | uplink queueing, serialization, propagation | 354 ns | 658 ns |
| Spine → egress leaf | spine processing plus downlink queueing, serialization, propagation | 364 ns | 772 ns |
| Egress leaf → destination | configured destination processing | 10 ns | 10 ns |
| Destination → decision | wait for the latest required quote | 508 ns | 912 ns |
| Source → decision | complete modeled information path | 1,550 ns | 1,650 ns |

Venue books become ready at 1,346, 1,142, and 1,650 simulated ns; ranking is evaluated at 1,650 ns. The two middle trace intervals cannot be subdivided further from current instrumentation. Per-stage percentiles must not be summed: they may select different packets and queueing is correlated across stages.

Decode, book update, and ranking execute inside event callbacks without advancing simulated time, so the report labels them `instantaneous_model_stages`. This means “zero duration in the model,” not zero CPU or hardware latency. CPU wall-clock benchmarks remain separate because combining their clock with simulated timestamps would create a meaningless end-to-end number.

Run with:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target stage_latency
./build/stage_latency --verify > stage_latency.json
python3 experiments/validate_stage_latency.py stage_latency.json
```

CI validates and publishes the report. Six packets in one topology do not establish production latency dominance, a tail distribution, or physical timing.
