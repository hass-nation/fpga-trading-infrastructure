# Dual-clock ingress and packet resynchronization

The new `cdc_streaming_opportunity_ranker` is an opt-in wrapper around the
unmodified single-clock 64-bit ranker. The receive interface uses `rx_clock`;
batch requests, descriptors, scoring, results and statistics use `clock`.
No software descriptor or result is silently transferred between clock domains.

```
RX domain: 75-bit {SOP,batch_last,last,keep[7:0],data[63:0]}
    ready/valid -> dual-clock FIFO (default eight complete beats)
                                |  Gray pointer synchronization
Rank domain: -> SOP recovery -> existing wide decoder -> metadata FIFO
              -> descriptor join -> score pipeline -> top-K
```

## CDC and reset contract

`async_stream_fifo` supports power-of-two depths >= 2. Each clock domain owns a
binary address/wrap pointer and its registered Gray equivalent. A two-register
synchronizer transfers each Gray pointer to the other domain, where registered
full/empty compares use synchronized pointers only. All entries can be used;
flags may remain pessimistically asserted for several local clocks after an
opposite-domain transfer. A read holds the payload stable under backpressure;
the writer cannot reclaim that address until the reader's pointer propagates.
Only the pointers cross synchronizers, not individual payload bits. The memory
uses a write clock and asynchronously addressed read port; map to suitable
implementation-specific storage before device sign-off.

The wrapper asynchronously asserts both resets from the same `reset_n`, then
releases each through two local rising edges. The clocks need not run together,
and the FIFO can accept traffic while the consumer clock is stopped until full.
A reset intentionally discards every in-flight word, partial packet, descriptor
join and result. Upstream must restart the batch and descriptors. Independent
one-sided reset is unsupported. Ready is suppressed during local reset; host
transactions must obey ready/valid and hold all fields stable under stalls.

Gray coding does **not** by itself ensure a physically safe crossing. Board
integration requires assigning clock constraints, verifying the two-stage
synchronizers are preserved and placed appropriately, bounding delay/skew of
each Gray bus to no more than the corresponding source clock period, checking
reset recovery/removal and storage implementation, and reviewing MTBF. Do not
blanket-false-path the Gray buses without a separate skew/delay constraint.
The CI model, digital simulation and mapped synthesis are not CDC sign-off,
physical timing, metastability simulation, or a hardware throughput benchmark.

## Packet recovery and batch ownership

The source must assert `rx_sop` on the first accepted word of every packet;
`rx_last` and `rx_batch_last` retain the existing format. All flags travel with
data through the FIFO. At idle framing, a non-SOP beat is discarded; it has no
corresponding descriptor. If SOP arrives while a packet is open, the framer
holds that new SOP at the FIFO head and injects a single synthetic terminal
word with `keep=0`, `last=1`, `batch_last=0`. The wide decoder therefore emits
exactly one malformed frame for the unterminated packet, preserving the
one-descriptor-per-start contract. The next SOP is forwarded only after that
synthetic beat is accepted. Subsequent valid packets are still decoded, and
batch-level errors suppress actionable ranking results. An explicit last on a
short/oversize packet still uses the existing decoder validation.

SOP cannot recover a lost **batch** terminator, corrupted SOP itself, or a
missing host descriptor. A missing last with no following SOP also cannot be
detected without a timeout policy. For such faults the host must reset both
clocks' state and replay/restart the batch. Orphan traffic is discarded and
counted, not treated as a descriptor-consuming malformed packet; host-side
telemetry must monitor the counter if orphan traffic is unacceptable. A batch
can be queued in the CDC FIFO before the ranker requests it; the ranker only
consumes it after the next batch handshake. No next-batch word may be moved
into the previous batch. Counter `accepted_word_count` counts rank-domain
words including injected synthetic words, not raw receive beats. The new
`orphan_words` and `recovered_packets` counters are cumulative rank-clock
statistics (wrap at 64 bits, clear on reset). Existing per-batch counters retain
their original semantics.

## Performance and verification

The normal-path framer is combinational, with no added per-word service bubble.
For a continuously ready sink and sufficiently filled FIFO, one word can be
transferred per local clock. A complete frame still takes five beats. CDC
startup/flag pessimism, differing clock frequency, downstream backpressure and
reset/recovery all affect end-to-end throughput; no numeric speedup is claimed.

CI's dedicated `cdc` job runs:

- An exhaustive software model at depths 2, 4 and 8 with arbitrary write/read
  edges including simultaneous edges; validates conservative flags, reference
  occupancy, pointer increments and one-bit Gray transitions. It does not
  prove RTL, memory ordering, physical skew or metastability behavior.
- RTL FIFO simulations at three depths and three clock ratios (write faster,
  read faster and equal/phase-offset), 2,048 checked payloads per long run,
  repeated wrap, full and empty, held output and reset while a clock is stopped.
- A directed framer scoreboard for orphan traffic, held SOP and repeated repair
  during sink stalls, with explicit count and termination-field checks.
- Two complete dual-clock ranker regressions using the independent 16-batch,
  640-frame C++ oracle, plus packet repair, reset and prequeued-batch isolation.
- ECP5 technology-mapped synthesis of the integrated default wrapper and a
  JSON report with exact source hashes and primitive counts. No P&R is claimed.

Run the `cdc` steps from `.github/workflows/ci.yml` to reproduce. The CI artifact
`cdc-ranker-results` contains the raw simulator logs, model report and mapped
resource estimates. The original single-clock tests and route remain intact.

For the follow-on latency matrix, two-clock ECP5 placement and routed Gray-bus audit,
see [timing and latency characterization](cdc_timing_and_latency.md).
