# RTL arithmetic verification
The signed saturation comparisons must cast concatenated bounds to signed values: SystemVerilog concatenations are unsigned. Otherwise negative intermediate results can be mistaken for positive overflow.
The scoreboard drives inputs on falling edges, samples transfers on rising edges, and compares 2,048 seeded vectors against a separately expressed integer clamp model, including mixed signs and randomized backpressure. The test checks IDs, scores, saturation flags and counters. This is simulation only, not physical FPGA timing.

The decoder test checks exact little-endian reconstruction, signed fields, malformed-field reporting, output stability under three stalled cycles, and byte/message counters. The top-K test checks replacement, rejection, count tracking, and the complete deterministic tie order for a four-entry instance. CI also runs generic Yosys `proc; opt; check` passes on all three modules.

These are module-level deterministic tests. They are not exhaustive formal proofs, generated C++/RTL co-simulation, clock-domain-crossing analysis, timing closure, or device resource reports.
