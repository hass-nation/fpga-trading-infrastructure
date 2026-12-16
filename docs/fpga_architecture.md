# FPGA opportunity scoring architecture

The first Milestone 4 block is a two-register elastic streaming pipeline. Stage 1 captures one candidate per cycle when `input_valid && input_ready`; stage 2 computes the fixed-point score and holds it under downstream backpressure. The interface follows valid/ready semantics and can sustain an initiation interval of one cycle when unstalled. Latency is two rising edges from accepted input to registered output under no backpressure.

The pipeline implements the Milestone 3 score directly with parameterized signed width: gross-profit reward, fee penalty, liquidity reward, absolute-position exposure penalty, quote-age penalty, and execution-latency penalty. Every multiply and accumulation saturates to the configured width. The output saturation flag is the OR of all intermediate overflows; the minimum signed position is mapped to maximum positive magnitude and flagged through subsequent exposure saturation when applicable.

Metadata travels with the score. Cycle, accepted, emitted, stalled-cycle, and saturated-result counters provide architectural observability. Asynchronous active-low reset clears valid state and counters. Both pipeline registers obey backpressure; no accepted item may be overwritten.

This is generic RTL only. CI performs Icarus RTL simulation and a generic Yosys process/check pass. No clock frequency, device utilization, place-and-route timing, or physical FPGA latency is claimed from these results. Top-K storage, binary market-data decoding, and hardware ranking arbitration remain the next RTL slice.
