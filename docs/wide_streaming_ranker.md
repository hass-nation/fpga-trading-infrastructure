# Wide streaming FPGA ranker (64-bit ingress)

The 64-bit variant reuses the frame/descriptor join, six-stage saturating
score pipeline and top-K engine from the serial ranker. Both transport
adapters use the same `opportunity_rank_core`. The existing byte-stream port
and descriptor-authoritative batch completion remain backward compatible.

## Data plane

```
64-bit word ready/valid + keep + last + batch_last
        |
wide_market_frame_decoder (packet validation, one held decoded frame)
        |
stream_fifo (98-bit metadata, default depth 4)
        |
opportunity_rank_core <-- independent host descriptor ready/valid
        |
six-stage scorer -> top-K -> stable ranked result stream
```

Each 38-byte message is exactly five handshakes: four 8-byte words with
`keep=0xff`, then six bytes with `keep=0x3f` and `word_last=1`.
Bytes occupy ascending little-endian lanes, unused high lanes are ignored.
The host asserts `word_batch_last` on the final packet's last word. The
framer holds a complete output when the FIFO is full; the FIFO supports
simultaneous push/pop at full occupancy and works with non-power-of-two
depths. It stores the 64-bit sequence, 32-bit instrument and two flag bits
rather than the unused raw order ID, price or quantity. The host still
provides one opportunity descriptor for each packet, including skipped
and malformed packets; it is responsible for calculating profits and risk.

The wire batch terminator closes ingress immediately. The shared core
compares descriptor and wire last flags instead of trusting an early host
descriptor to terminate a batch. Wrong keep, short packets, oversized
packets, premature batch-last, invalid market fields, and mismatched
sequence or last produce a batch-level terminal error. Oversized packets
are drained to their explicit last and produce one malformed frame, not
one frame per extra beat. Missing wire last or missing descriptor requires
host reset; there is no hidden timeout or automatic resynchronization.
No next-batch word is accepted until the next batch handshake. Reset
discards partial packets, buffered metadata, and ranks.

## Throughput and storage

In an unstalled stream the theoretical ingress service interval changes
from 38 byte beats plus the serial join cycle (39 cycles) to 5 word beats
per message (7.8x fewer ingress service cycles). The first message still
incurs decoder/FIFO/batch and score-pipeline overhead; 7.8x is **not a
measured end-to-end speedup**. At default FIFO depth, four metadata entries
(4 x 98 bits) plus one held decoder output absorb burstiness. Output ranking
and descriptor processing can still backpressure input. Counters include
actual accepted words, frame count, word and frame stall cycles, and FIFO
high-water mark. The wide testbench checks 40 unstalled packets complete in
at most 245 clock cycles, including result draining with stalls.

## Verification and reproduction

From the repository root:

```sh
g++ -std=c++20 -O2 -Wall -Wextra -Werror -Imarket_data \
  fpga/tools/generate_stream_vectors.cpp -o generate_stream_vectors
./generate_stream_vectors > stream_vectors.txt
python3 fpga/tools/validate_stream_vectors.py stream_vectors.txt
python3 fpga/tools/validate_wide_transport.py stream_vectors.txt

iverilog -g2012 -Wall -s wide_decoder_tb -o wide_decoder_tb \
  fpga/rtl/wide_market_frame_decoder.sv fpga/testbench/wide_decoder_tb.sv
vvp wide_decoder_tb
iverilog -g2012 -Wall -s wide_streaming_ranker_tb -o wide_streaming_ranker_tb \
  fpga/rtl/wide_market_frame_decoder.sv fpga/rtl/stream_fifo.sv \
  fpga/rtl/opportunity_rank_core.sv fpga/rtl/pipelined_saturating_score.sv \
  fpga/rtl/top_k_selector.sv fpga/rtl/wide_streaming_opportunity_ranker.sv \
  fpga/testbench/wide_streaming_ranker_tb.sv
vvp wide_streaming_ranker_tb +vectors=stream_vectors.txt

python3 fpga/tools/prove_stream_fifo.py --output wide_fifo_proof.json
python3 fpga/tools/ecp5_wide_ranker_place_route.py --output wide_ranker_pnr.json
```

The host contract model exercises the same packed frames at four FIFO
depths and five framing-fault variants. It also enumerates all reachable
one-bit ring FIFO states at depths 2, 3, 4 and 7 against an abstract queue.
It is an independent software
model, **not RTL simulation**. The testbenches cover complete-packet
endian decoding, malformed framing recovery, full-buffer stalls and
reset, byte-to-word equivalence via the original 640-frame scoring
oracle, and mismatched descriptor last. Yosys SAT checks FIFO occupancy,
order and ready/valid against an independent shift-register model for
arbitrary inputs at depths 2, 3, 4 over 16 clock steps. This is a bounded
proof, not induction or cross-clock verification.

CI also synthesizes and routes the complete wide ingress, FIFO and ranker
with a narrow-pin scan harness. The ECP5-85F CABGA381 speed grade 6
implementation uses seed 1, a 20 MHz target, and records actual estimated
Fmax and whether the target was met. Timing miss is reported rather than
hidden, while an implementation failure fails CI. The scan harness adds
registers and has unconstrained external pins; estimates are not board
measurements, and its resource counts are not directly comparable to the
bare serial ranker. No bitstream is deployed to physical hardware.

For an independent receive clock and explicit SOP-based packet recovery, see
[the dual-clock wrapper](cdc_streaming_ranker.md). The single-clock interface
and its reset/recovery semantics above remain unchanged.
