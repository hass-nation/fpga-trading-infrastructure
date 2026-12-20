# ECP5 target implementation

Two 32-bit dynamic-weight scorers are synthesized with Yosys `synth_ecp5`, placed and routed with nextpnr-ecp5, and targeted at the slowest speed grade of an LFE5U-85F in CABGA381. The original design has input and output registers around one combinational score expression. The alternative splits identical stage-saturating semantics across six elastic registers with an initiation interval of one. The device provides 84K LUTs and 156 18×18 multipliers according to the [Lattice ECP5 family table](https://www.latticesemi.com/en/Products/FPGAandCPLD/ECP5). The open flow follows the [Project Trellis](https://github.com/YosysHQ/prjtrellis) database.

The implementation harness generates changing operands and weights internally so the scorer cannot be optimized into constants, then exposes its registered score, valid, and saturation outputs. It is deliberately not presented as a deployable board interface: pins are unconstrained, no external protocol is connected, and the generated text configuration is not programmed.

## Reproduced result

| Metric | Two registers | Six-register arithmetic pipeline |
|---|---:|---:|
| Clock constraint | 5 MHz | 30 MHz |
| nextpnr estimated maximum | 12.868 MHz | 38.258 MHz |
| Cycle latency | 2 | 6 |
| Initiation interval | 1 | 1 |
| ECP5 logic cells | 3,059 | 2,820 |
| Flip-flops | 163 | 643 |
| 18×18 multipliers | 28 | 28 |
| 18 Kbit block RAM | 0 | 0 |

At seed 1 both architectures meet their declared constraints. Pipelining raises the open-flow maximum estimate by 2.97× while adding four cycles and 480 flip-flops; DSP use is unchanged and mapped logic falls slightly. A 50 MHz attempt still failed at 38.258 MHz, so 30 MHz—not 50 MHz—is the checked constraint. Tool versions, hashes, seeds, targets, constraints, utilization, and timing estimates are recorded in JSON.

Run on Ubuntu 24.04 with `yosys` and `nextpnr-ecp5` installed:

```sh
python3 fpga/tools/ecp5_place_route.py --output ecp5_place_route.json
python3 fpga/tools/validate_ecp5_report.py ecp5_place_route.json
```

Both reported frequencies are nextpnr estimates for one seed and an open device model. They are not vendor timing sign-off, guaranteed clocks, measured board performance, or permission to convert cycles into physical latency. The same 512 generated CPU vectors—including saturation boundaries—pass through both RTL architectures under randomized output backpressure and reset flushing.
