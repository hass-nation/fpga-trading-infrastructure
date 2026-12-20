# ECP5 target implementation

The 32-bit dynamic-weight scorer is synthesized with Yosys `synth_ecp5`, placed and routed with nextpnr-ecp5, and targeted at the slowest speed grade of an LFE5U-85F in CABGA381. The named device provides 84K LUTs and 156 18×18 multipliers according to the [Lattice ECP5 family table](https://www.latticesemi.com/en/Products/FPGAandCPLD/ECP5). The open flow follows the [Project Trellis](https://github.com/YosysHQ/prjtrellis) ECP5 architecture database.

The implementation harness generates changing operands and weights internally so the scorer cannot be optimized into constants, then exposes its registered score, valid, and saturation outputs. It is deliberately not presented as a deployable board interface: pins are unconstrained, no external protocol is connected, and the generated text configuration is not programmed.

## Reproduced result

| Metric | Routed result |
|---|---:|
| Clock constraint | 5.000 MHz |
| nextpnr estimated maximum | 12.868 MHz |
| ECP5 logic cells | 3,059 / 83,640 |
| Flip-flops | 163 / 83,640 |
| 18×18 multipliers | 28 / 156 |
| 18 Kbit block RAM | 0 / 208 |
| I/O cells | 36 / 365 |

Seed 1 meets the 5 MHz constraint. A preliminary 50 MHz attempt failed: the unmodified scorer's single combinational scoring stage is too deep, confirming that the current two-register elastic wrapper is not a high-frequency arithmetic pipeline. The checked result uses Yosys 0.33 and nextpnr 0.6; tool versions, source hashes, seed, target, constraint, utilization, achieved estimate, and routed-configuration hash are recorded in JSON.

Run on Ubuntu 24.04 with `yosys` and `nextpnr-ecp5` installed:

```sh
python3 fpga/tools/ecp5_place_route.py --output ecp5_place_route.json
python3 fpga/tools/validate_ecp5_report.py ecp5_place_route.json
```

The reported 12.868 MHz is a nextpnr static timing estimate for one seed and open device model. It is not vendor timing sign-off, a guaranteed clock, measured board performance, or a conversion of RTL cycles into physical latency. The next architectural step is to register term products and saturation reductions across multiple elastic stages, then compare cycle latency, initiation interval, resources, and routed timing using identical vectors.
