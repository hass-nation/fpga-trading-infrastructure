# RTL arithmetic verification
The signed saturation comparisons must cast concatenated bounds to signed values: SystemVerilog concatenations are unsigned. Otherwise negative intermediate results can be mistaken for positive overflow.
The scoreboard drives inputs on falling edges, samples transfers on rising edges, and compares 2,048 seeded vectors against a separately expressed integer clamp model, including mixed signs and randomized backpressure. The test checks IDs, scores, saturation flags and counters. This is simulation only, not physical FPGA timing.
