# Congestion-to-opportunity experiment

This controlled deterministic experiment connects fabric outcomes to the existing market-data reconstruction and opportunity prioritizer. All regimes use one spine, 1 Gb/s links, 50 ns propagation, 10 ns switch processing, six 38-byte quote messages from three venues, and a 3,000 ns stale-quote threshold. Background traffic consists of four simultaneous 256-byte packets on the converged path.

| Regime | Buffer | Background | Drops | Quote p99 | Valid books | Opportunities |
|---|---:|---:|---:|---:|---:|---:|
| Baseline | 4,096 B | 0 | 0 | 2,158 ns | 3 | 3 |
| Queued | 4,096 B | 4 packets | 0 | 11,486 ns | 3 | 0 |
| Overload | 512 B | 4 packets | 6 | 1,042 ns | 1 | 0 |

The queued regime isolates delay: all six quotes arrive and all three books are valid, but the latest observation makes the quotes older than the configured threshold, eliminating the three baseline opportunities. The overload regime isolates finite-buffer loss: only two quote messages arrive, leaving one complete book and no cross-venue pair. The overload p99 is lower because it is calculated only from the two surviving quotes; it must not be interpreted as better network service.

Run and validate:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target congestion_opportunity
./build/congestion_opportunity --verify > congestion_opportunity.json
python3 experiments/validate_congestion.py congestion_opportunity.json
```

CI compares regenerated JSON with `experiments/reports/congestion_opportunity.json`. These three cases demonstrate mechanisms within this simulator, not general workload sensitivity, causal evidence from a physical network, or a statistically estimated latency distribution. Six quote samples per regime are insufficient for production tail claims.
