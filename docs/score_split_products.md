# Registered partial-product scoring (milestone 15)

The existing six-stage optimized scorer is still the default, preserving
its cycle contract. Set `SPLIT_PRODUCTS=1` on the serial, wide, or CDC ranker
to choose the throughput-focused alternative (overrides `OPTIMIZED_SCORE`).
Both sustain one transaction per clock with continuous input and ready output.
The new mode adds six unstalled cycles and twelve total elastic entries.
No externally visible arithmetic or ordering change is intended.

For signed W-bit operands, split each into an unsigned low half (zero extended)
and signed high half. Register four independent partial products, register the
signed cross-term sum and concatenated non-overlapping outer terms, then
register the full 2W-bit result. Only then clamp to W bits. At W=32 each
multiplication's operands fit an ECP5 18x18 DSP. The sign-extension clamp
remains precise for negative and positive overflow, including odd widths.
No arithmetic is truncated early, and MIN-position absolute clipping doesn't
itself contribute a saturation flag.

| Register | Operation |
|---|---|
| 0 | Capture operands, clipped absolute position, metadata |
| 1 | Six sets of independent partial products |
| 2 | Cross-term sums and packed outer terms |
| 3 | Full precision product recombination |
| 4 | Six product clamps |
| 5 | Inventory partial products; saturated gross minus fee |
| 6 | Inventory cross/outer; saturated liquidity addition |
| 7 | Full inventory product |
| 8 | Inventory clamp |
| 9 | Saturated inventory subtraction |
| 10 | Saturated age subtraction |
| 11 | Saturated latency subtraction; sticky flag and result |

Age and latency multiplication can run early because they are independent,
but their subtraction remains in the original order. Each register boundary
has separate ready/valid and advance; every metadata field, weight and
arithmetic flag advances only with its corresponding transaction.
The enclosing rank core's four-bit outstanding counter fits twelve entries.
Reset flushes valid bits and telemetry; unqualified data registers need not reset.

## Verification and tradeoffs

CI uses 28,672 independent arbitrary-precision oracle vectors across seven
even/odd widths, verifies metadata and sticky saturation, full-pipeline reset,
exact twelve-clock latency, II=1, stable blocked output and counters. A
bounded small-width SAT miter verifies actual multiplication stages against
a full-width behavioral multiply under arbitrary independent stage enables.
The CDC CPU/RTL differential regression with two RX clock rates and the
18-case latency matrix also run in split mode.

The ECP5 scan harness routes reference, optimized, and split with two matched
seeds. The comparator requires common sources, tools and target, both clock
constraints and Gray path audits, and reports Fmax, DSP/logic/register changes,
critical paths and the estimated scorer cycle latency at routed Fmax. Both
comparisons have the existing two-seed improvement and 10% geometric-mean
target. A higher Fmax alone is not proof of lower end-to-end latency: twelve
cycles can cost more time than six, and transport can be the bottleneck.
No physical FPGA measurement, deployed board bitstream or CDC sign-off is
claimed. Actual results are recorded by CI, not assumed here.
