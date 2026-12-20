# Factorial network tail-latency experiment

This deterministic full-factorial experiment runs all 128 combinations of seven two-level factors through the production leaf–spine model, binary codec, sequence validation, venue books, and opportunity prioritizer.

| Factor | Levels |
|---|---|
| Spine count | 1, 2 |
| Link bandwidth | 1, 10 Gbit/s |
| Per-link buffer | 512, 8,192 bytes |
| Background burst | 0, 8 × 512-byte packets |
| Queue | FIFO, non-preemptive strict priority |
| Switching | store-and-forward, 32-byte cut-through prefix |
| ECMP seed | 0, `0x9e3779b97f4a7c15` |

Each case offers six quote packets. The analyzer aggregates delivered-quote latency, quote drop rate, and the fraction of cases retaining at least one non-stale cross-venue opportunity. Every factor level represents 64 cases.

| Comparison | Quote p99 (ns) | Drop rate | Opportunity-case rate |
|---|---:|---:|---:|
| 1 vs 2 spines | 37,806 vs 25,314 | 20.83% vs 20.83% | 68.75% vs 68.75% |
| 1 vs 10 Gbit/s | 37,806 vs 3,851 | 20.83% vs 20.83% | 62.5% vs 75.0% |
| 512 vs 8,192-byte buffer | 2,158 vs 37,806 | 41.67% vs 0% | 50.0% vs 87.5% |
| Idle vs eight-packet burst | 2,158 vs 37,806 | 0% vs 41.67% | 100% vs 37.5% |
| FIFO vs strict priority | 37,806 vs 9,134 | 20.83% vs 20.83% | 62.5% vs 75.0% |
| Cut-through vs store-and-forward | 34,526 vs 37,806 | 25.0% vs 16.67% | 68.75% vs 68.75% |

The small buffer's low p99 is not an improvement: 160 of 384 quotes at that level are absent from the latency distribution. Similarly, cut-through lowers delivered-packet p99 but increases loss under this packet-level prefix model. Strict priority does not preempt an active background frame, yet it materially protects queued quote traffic without changing aggregate quote loss. More spines lower tail latency but do not change opportunity survival after averaging across all other factors. The two ECMP seeds have identical marginal summaries, although the report hash covers every individual factorial cell; a wider seed sweep is needed for routing-distribution claims.

Reproduce with:

```sh
cmake --build build --target network_factorial
./build/network_factorial --verify | python3 experiments/analyze_network_factorial.py > network_factorial.json
python3 experiments/validate_network_factorial.py network_factorial.json
```

These are marginal associations within a synthetic deterministic grid. They are not physical-network measurements, confidence intervals, causal estimates, or production tail distributions.
