# RTL arithmetic verification
The signed saturation comparisons must cast concatenated bounds to signed values: SystemVerilog concatenations are unsigned. Otherwise negative intermediate results can be mistaken for positive overflow.
The scoreboard drives inputs on falling edges, samples transfers on rising edges, and compares 2,048 seeded vectors against a separately expressed integer clamp model, including mixed signs and randomized backpressure. The test checks IDs, scores, saturation flags and counters. This is simulation only, not physical FPGA timing.

The decoder test checks exact little-endian reconstruction, signed fields, malformed-field reporting, output stability under three stalled cycles, and byte/message counters. The top-K test checks replacement, rejection, count tracking, and the complete deterministic tie order for a four-entry instance. CI also runs generic Yosys `proc; opt; check` passes on all three modules.

These are module-level deterministic tests. They are not exhaustive formal proofs, generated C++/RTL co-simulation, clock-domain-crossing analysis, timing closure, or device resource reports.

## CPU/RTL differential verification

`generate_score_vectors` uses the production C++ `trading::Arithmetic` implementation to emit 512 deterministic 64-bit scoring transactions and expected results. The set includes signed random operands and explicit maximum, minimum, and minimum-position saturation cases. Both an Icarus SystemVerilog scoreboard and a cocotb test running on Verilator consume the same generated artifact. They compare score, saturation flag, gross profit, fees, quantity, and all IDs.

The tests apply deterministic randomized output backpressure and asynchronously assert reset after accepting a poison transaction, verifying that it is flushed before the generated stream begins. The cocotb runner parses its JUnit XML and exits unsuccessfully on any failed test so internal cocotb failures cannot appear as a green CI step.

The reproduced CI run processed all 512 vectors with 95 Icarus stall cycles and three saturated results; cocotb reported `TESTS=1 PASS=1 FAIL=0`. This is seeded differential simulation, not an exhaustive proof, metastability/CDC analysis, or physical timing validation.
