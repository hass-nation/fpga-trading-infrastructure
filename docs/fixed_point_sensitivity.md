# Fixed-point ranking sensitivity

This experiment applies the scorer's real arithmetic order—signed multiplication and addition/subtraction with saturation after every operation—to 256 deterministic batches of 32 candidates. Signed 16-, 32-, and 64-bit results are ranked against a signed 128-bit oracle that does not saturate. Ties use candidate ID, making every comparison reproducible. The input ranges deliberately stress intermediate products; they are a synthetic sensitivity workload, not calibrated market data.

| Width | Top-1 agreement | Mean top-5 overlap | Pairwise concordance | Candidate saturation | Adjacent ties |
|---:|---:|---:|---:|---:|---:|
| 16 | 0.050781 | 0.153906 | 0.499661 | 1.000000 | 7,934 |
| 32 | 1.000000 | 1.000000 | 0.998519 | 0.051514 | 0 |
| 64 | 1.000000 | 1.000000 | 1.000000 | 0.000000 | 0 |

For this workload, 16-bit arithmetic is unusable: every candidate saturates and ranking agreement is approximately random. Five percent of 32-bit candidates saturate, changing some lower-ranked pairwise orderings, although no top-1 or top-5 decision changes. The 64-bit implementation exactly matches the oracle. This does not prove 32 or 64 bits sufficient for another feature scale or weight set; range analysis must be repeated when the scoring configuration changes.

The current scorer uses integer fixed-point values whose scale is supplied by the scenario and performs no implicit Q-format rescaling. Therefore this experiment studies representable range and stage saturation, not fractional rounding. A future Q-format study would need an explicit rounding mode and scale alignment after multiplication before it could claim fractional-precision results.

Reproduce with:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target fixed_point_sensitivity
./build/fixed_point_sensitivity --verify > fixed_point_sensitivity.json
python3 experiments/validate_fixed_point.py fixed_point_sensitivity.json
```

CI validates invariants, regenerates the report, compares it semantically with the checked JSON, and publishes it. The experiment measures ranking behavior only; it is not a hardware timing, profitability, or production-workload result.
