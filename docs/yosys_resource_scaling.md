# Generic Yosys resource scaling

CI elaborates the scoring pipeline at widths 16, 32, and 64; the selector at K=2, 4, and 8 with 32-bit values; and the fixed decoder. The flow is `read_verilog; chparam; hierarchy; proc; opt; memory_map; techmap; opt; check; stat -json` using Yosys 0.52. Each run records source SHA-256 hashes, parameters, wire counts, and generic cells by type in `fpga/reports/yosys_resource_scaling.json`.

The sweep is executed twice and the generated files must be byte-identical. CI also compares the generated JSON semantically with the checked-in baseline, making intentional RTL/resource changes explicit in review.

| Configuration | Generic cells | Wire bits |
|---|---:|---:|
| Scorer WIDTH=16 | 16,646 | 30,180 |
| Scorer WIDTH=32 | 55,413 | 101,947 |
| Scorer WIDTH=64 | 200,103 | 374,700 |
| Top-K K=2 | 5,140 | 6,789 |
| Top-K K=4 | 9,426 | 12,361 |
| Top-K K=8 | 17,708 | 23,092 |
| Decoder | 1,665 | 2,276 |

The scorer's generic gate count grows superlinearly with width because the flow expands multipliers into Boolean logic. The selector grows approximately linearly over the measured K values, while its combinational insertion path also lengthens.

These figures are not FPGA utilization. No vendor architecture, LUT packing, DSP or BRAM inference, clock constraint, placement, routing, power analysis, or timing analysis is present. Counts are specific to this RTL, flow, and Yosys version and cannot support frequency or physical-latency claims.
