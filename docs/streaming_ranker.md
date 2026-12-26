# Streaming FPGA opportunity ranking

The integrated module is `fpga/rtl/streaming_opportunity_ranker.sv`.
It composes the existing 38-byte binary market decoder, six-stage elastic
saturating scorer and top-K selector without modifying their published resource
baselines. The host remains responsible for reconstruction, pricing, risk and
opportunity eligibility. A descriptor associates host-computed opportunity
inputs with a market frame by original sequence; the decoded instrument
provides the ranking identity. No raw market price is treated as profit.

## Protocol

1. Handshake `batch_valid/batch_ready` with a nonzero first expected sequence.
2. Send 38 little-endian bytes per frame via `byte_valid/byte_ready`.
3. Supply exactly one descriptor per frame, including skipped frames, and set
   `descriptor_last` on the final one. Hold valid and fields until ready.
4. The join checks frame integrity, contiguous sequence, descriptor sequence,
   and eligible descriptor constraints: positive quantity, gross greater than
   nonnegative fees, nonnegative age and latency, distinct nonzero venues.
   The batch rejects all results if any frame or join is invalid.
5. The score pipeline can be paused with `rank_enable`. The last descriptor
   closes ingress; outstanding candidates drain before rank output begins.
6. Read descending results using valid/ready. Metadata and last/error flags
   remain stable under stalls. An empty or invalid batch produces exactly one
   terminal beat with no candidate; an invalid batch sets error.
   Only after consuming the final beat may the next batch start.

Ranking is descending score, net profit, quantity, then ascending buy venue,
sell venue, instrument and sequence. Sequence is packed below instrument
in the existing selector's ID field, so exact ties preserve earliest source
sequence. Aggregate counters describe the current batch and are cleared on
the next batch handshake. A candidate admitted before a later batch error may
still increment counts but is never exposed as an actionable rank. Reset
discards all in-flight frames and results.

The receiver holds one complete frame while waiting for its descriptor;
ingress is deliberately single-frame buffered. The scorer may accept one
candidate per cycle, but the integrated interface cannot: the serial ingress
needs 38 byte handshakes and a separate descriptor join. A missing descriptor
or absent last marker stalls until host intervention/reset; there is no timeout
or automatic sequence resynchronization. A valid protocol batch has at least
one frame. K must be at least 2, WIDTH is 32 by default.

## Reproduce

```sh
g++ -std=c++20 -O2 -Wall -Wextra -Werror -Imarket_data \
  fpga/tools/generate_stream_vectors.cpp -o generate_stream_vectors
./generate_stream_vectors > stream_vectors.txt
python3 fpga/tools/validate_stream_vectors.py stream_vectors.txt
iverilog -g2012 -Wall -s streaming_ranker_tb -o streaming_ranker_tb \
  fpga/rtl/binary_message_decoder.sv fpga/rtl/pipelined_saturating_score.sv \
  fpga/rtl/top_k_selector.sv fpga/rtl/opportunity_rank_core.sv \
  fpga/rtl/streaming_opportunity_ranker.sv \
  fpga/testbench/streaming_ranker_tb.sv
vvp streaming_ranker_tb +vectors=stream_vectors.txt
python3 fpga/tools/synthesize_streaming_ranker.py --output streaming_ranker_synthesis.json
```

The independent C++ fixed-width oracle emits 640 actual encoded market frames
in 16 batches, including deterministic random descriptors, ties, signed
saturation, malformed frames, gaps, sequence maximum and empty outputs. The independent Python validator recomputes every
expected rank and aggregate from the encoded bytes using arbitrary-precision
arithmetic and explicit 32-bit saturation.
The testbench exercises byte/descriptor stalls, a paused ranking sink, reset
mid-frame, full scoreboard comparison and output stability. CI publishes
simulation-cycle counts and ECP5 mapped primitive counts, not physical latency
or achieved clock frequency. Place-and-route with a board-specific interface
and clock constraints is a separate milestone.

The ranking and frame/descriptor join logic is shared with the [64-bit wide ingress](wide_streaming_ranker.md).
