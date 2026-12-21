# A Reproducible FPGA Trading-Infrastructure Research Platform

## Abstract

This work develops a deterministic research platform spanning a C++20 exchange, binary market data, a discrete-event leaf–spine fabric, multi-venue opportunity prioritization, execution feedback, and synthesizable SystemVerilog. Its purpose is to study architecture and verification—not to claim live-trading profitability or physical FPGA performance. The exchange is checked against an independent matcher over 50,000 seeded events. CPU and RTL scoring share defined signed saturating arithmetic and are compared over 512 generated vectors under randomized backpressure and reset. A generic Yosys sweep measures elaborated logic scaling, while a reproducible CPU harness retains raw timing samples and environment metadata. On one four-thread Linux CI runner, the optimized book processed a 2,000-event batch at 324,322 ns p50 versus 1,209,439 ns for the linear oracle. The two opportunity implementations were effectively tied for the tested 20-ranking batch. Routing equivalent two- and six-register scorers on an ECP5-85 raises the open-flow estimate from 12.868 to 38.258 MHz at the cost of four cycles and 480 flip-flops. The end-to-end scenario delivers six market-data packets, then two orders, two acknowledgements, and two fills; both legs reconcile position at simulated time 4286 ns. Controlled experiments cover congestion mechanisms, stage attribution, and integer-width ranking sensitivity; physical hardware performance, acceleration advantage, and broad workload generalization remain open.

## Research questions

| Question | Current evidence | Answer supported by this repository |
|---|---|---|
| How does data-centre congestion affect detection? | A controlled three-regime simulation compares baseline, lossless queueing, and finite-buffer overload. | In this fixed model, queueing raised quote p99 from 2,158 to 11,486 ns and made all three baseline opportunities stale; overload left one valid book and no opportunity. Broader workload sensitivity remains unmeasured. |
| Which stages dominate end-to-end latency? | Six packets are attributed across fabric trace intervals and synchronization wait in one lossless scenario. | The largest p99 modeled intervals are destination-to-decision wait (912 ns), spine-to-egress (772 ns), and ingress-to-spine (658 ns). Software callbacks consume zero simulated time, so CPU-stage dominance remains unanswered. |
| How does pipeline architecture affect throughput and cycle latency? | Two equivalent 32-bit scorers are routed on an ECP5-85: two registers around one expression versus six elastic arithmetic registers. | The deeper design raises nextpnr's estimate from 12.868 to 38.258 MHz and keeps initiation interval one, at the cost of latency rising from two to six cycles and 480 additional flip-flops. Physical-device performance remains unanswered. |
| How do precision choices affect ranking? | 256 seeded 32-candidate batches compare 16/32/64-bit stage-saturating arithmetic with an unsaturated signed 128-bit oracle. | On this stress workload, pairwise concordance is 0.499661/0.998519/1.000000 and saturation is 100%/5.15%/0%; workload-specific range analysis remains necessary. |
| When does acceleration provide an advantage? | CPU batches and RTL cycles use different boundaries and platforms. | **No measured answer.** A common workload on target hardware is required. |
| How do topology and queue management affect tail latency? | A balanced 128-case grid varies spines, bandwidth, buffers, load, queue, switching, and ECMP seed. | Two spines reduce quote p99 from 37,806 to 25,314 ns; strict priority reduces it to 9,134 ns and raises opportunity survival from 62.5% to 75%. These are model-specific marginal associations. |

## Related work

The local 38-byte format is deliberately not an exchange protocol. Nasdaq's official [TotalView-ITCH 5.0 specification](https://classic.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHSpecification.pdf) illustrates the richer event vocabulary and session context of a production feed. FIX [Simple Binary Encoding](https://www.fixtrading.org/wp-content/uploads/download-manager-files/Simple-Binary-Encoding-v2-RC2.pdf) similarly defines schema-driven binary representations for low-latency systems. These sources motivate fixed layouts and explicit endianness without implying compatibility.

Leaf–spine routing follows the broad Clos/ECMP pattern described by [RFC 7938](https://www.rfc-editor.org/rfc/rfc7938.html) and the multipath data-centre architecture evaluated in [VL2](https://web.eecs.umich.edu/~mosharaf/Readings/VL2.pdf). The implementation is intentionally much smaller: static flow hashing, directed links, and bounded packet-level queues. Its integer-time event queue follows the standard discrete-event concept documented by the [ns-3 simulator manual](https://www.nsnam.org/docs/release/3.44/manual/html/events.html), but no ns-3 equivalence result is claimed.

Prior FPGA trading work demonstrates why protocol parsing and decision logic are candidates for spatial pipelines; Leber, Geib, and Litz report a complete evaluated device in [High Frequency Trading Acceleration Using FPGAs](https://doi.org/10.1109/FPL.2011.64). In contrast, this project stops at behavioral simulation and generic synthesis. The open flow is grounded in Wolf and Glaser's [Yosys synthesis framework](https://clifford.at/wp-content/uploads/2026/12/clifford-archiv-83-yosys-austrochip2013.pdf) and the architecture-specific distinction discussed by [Yosys+nextpnr](https://arxiv.org/abs/1903.10407). JSON reports use the interchange syntax standardized by [RFC 8259](https://www.rfc-editor.org/rfc/rfc8259.html).

## System architecture

The platform is a set of independently testable layers:

```text
orders -> exchange book -> 38-byte updates -> leaf-spine fabric
       -> sequence-validated venue books -> CPU opportunity ranking
       -> generated score vectors -> RTL scorer/top-K verification
```

The integrated runner uses the codec, sequence tracker, fabric, market state, CPU prioritizer, exchange matcher, and execution tracker directly. FPGA verification remains a parallel differential path rather than pretending that an RTL simulator is a deployable inline accelerator.

## Exchange and market data

The exchange implements price-time priority, multiple instruments, limit/market orders, GTC/IOC/FOK behavior, partial fills, indexed cancel/amend, risk checks, tick/lot/notional rules, self-trade policies, and exchange sequencing. An ordered-level/list book prioritizes correctness and general price ranges. A bounded direct-addressed ladder with intrusive pooled nodes explores allocation-free steady-state order storage within a configured tick range. The reference matcher uses deliberately simple linear structures so randomized differential testing is less likely to share optimized implementation defects.

Market data uses fixed-width little-endian fields, strict length/field validation, monotonic sequence tracking, CRC32-framed journals, and transactional snapshot recovery. It omits production session framing, schema evolution, clock synchronization, entitlement, and exchange-specific semantics.

## Network simulation methodology

Simulation time is unsigned integer nanoseconds; simultaneous events are ordered by insertion sequence. Link delay is the sum of integer-ceiling serialization, propagation, and configured processing stages. Finite buffers count queued and active bytes and tail-drop excess traffic. The model supports FIFO and non-preemptive strict priority, store-and-forward and prefix cut-through, stable per-flow ECMP, deterministic incast/background traffic, source-replicated multicast, and bounded transport abstractions.

Analytical regressions anchor the model. A 100-byte packet serialized twice at 1 Gb/s with two 50 ns propagation delays and three 10 ns processing stages arrives at 1730 ns. A 250-byte buffer accepts two simultaneous 100-byte frames and drops the third. These checks validate implemented equations, not realism against a physical switch.

## FPGA accelerator

Three synthesizable blocks implement meaningful data-path work: a backpressured byte-stream decoder for the local wire format, an elastic signed saturating scoring pipeline, and a parameterized deterministic insertion-based top-K selector. Score metadata travels with pipeline results; invalid frames and saturation are observable. The design favors explicit arithmetic equivalence and small verifiable interfaces.

The insertion selector offers simple deterministic ordering but has a combinational path that grows with K. The scorer's multipliers expand dramatically under generic technology mapping. Fully parallel candidates could increase throughput at resource cost; sequential arithmetic could reuse multipliers at cycle cost; comparator trees or sorting networks could bound selection depth differently. None of those alternatives has yet been implemented and measured.

## Verification methodology

C++ unit tests cover order lifecycle, recovery, malformed input, gaps, risk, staleness, overflow, deterministic ties, link timing, queue behavior, routing, transports, and scenario integration. A 50,000-event seeded exchange differential and 500 randomized prioritizer states compare structurally independent references.

RTL tests use Icarus and Verilator/cocotb. A C++ generator emits 512 deterministic vectors from production saturating arithmetic. Consumers compare score, saturation, IDs, and metadata while applying randomized output backpressure; reset must flush accepted in-flight work. Decoder and selector tests cover malformed fields, stalls, replacement, and ties. CI also runs Debug, Release, AddressSanitizer, UndefinedBehaviorSanitizer, Yosys checks, report reproduction, and artifact validation. This is broad simulation evidence, not formal proof or CDC/timing sign-off.

## Experimental design

CPU timings use `steady_clock`, two warm-ups, 15 retained samples, and isolated reconstruction of each workload. The order-book batch contains 2,000 seeded events. The opportunity batch contains 20 rankings over 32 venues, four instruments, and top-K 16. Checksums must match before JSON is emitted. Environment metadata records Linux, GCC 15.2.0, four hardware threads, and the source commit.

Generic synthesis uses Yosys 0.52 with source hashes and a fixed `read_verilog; chparam; hierarchy; proc; opt; memory_map; techmap; opt; check; stat -json` flow. It sweeps scorer width and selector capacity, repeats generation byte-for-byte, and compares against a checked baseline.

The end-to-end scenario schedules bid/ask messages from three venues. Six encoded packets traverse a 1 Gb/s, two-leaf/two-spine model with 50 ns propagation, 10 ns processing, and a non-congesting buffer. Source times survive delivery so ranking includes modeled quote age. At decision time, the highest-ranked pair produces two IOC requests against pre-seeded real exchange books. Separate acknowledgement and fill packets return over the fabric, and fill receipt—not order submission—changes position. Follow-on experiments vary partial fill versus rejection, cancel-only versus residual hedge, lost/duplicated feedback under bounded idempotent recovery, and checksummed sequenced replay after restart. Generated reports are validated and compared semantically with checked baselines.

The network factorial runs every combination of seven two-level factors: one/two spines, 1/10 Gbit/s, 512/8,192-byte buffers, zero/eight background packets, FIFO/strict priority, store-and-forward/cut-through, and two ECMP seeds. Each of 128 cases offers six quotes. Marginal summaries pool 64 cases per factor level and always report quote loss beside delivered-packet percentiles.

## Results

### CPU profiles

| Workload | Implementation | Batch | p50 (ns) | p90 (ns) | p99 (ns) |
|---|---|---:|---:|---:|---:|
| Order book | optimized tree/list | 2,000 events | 324,322 | 337,255 | 345,251 |
| Order book | linear oracle | 2,000 events | 1,209,439 | 1,222,133 | 1,243,042 |
| Opportunity | bounded heap | 20 rankings | 4,136,375 | 4,306,204 | 4,460,096 |
| Opportunity | full-sort reference | 20 rankings | 4,135,594 | 4,207,760 | 4,508,436 |

The p50 order-book batch ratio is approximately 3.73× in favor of the optimized structure for this one workload. The opportunity p50 values differ by less than 0.02%; no optimized advantage is demonstrated. These are hosted-runner batch durations, not per-order production latency or a stable capacity estimate.

### Generic RTL scaling

| Configuration | Generic cells | Wire bits |
|---|---:|---:|
| Scorer WIDTH=16 | 16,646 | 30,180 |
| Scorer WIDTH=32 | 55,413 | 101,947 |
| Scorer WIDTH=64 | 200,103 | 374,700 |
| Top-K K=2 | 5,140 | 6,789 |
| Top-K K=4 | 9,426 | 12,361 |
| Top-K K=8 | 17,708 | 23,092 |
| Decoder | 1,665 | 2,276 |

The scorer grows superlinearly because generic mapping expands arithmetic into Boolean cells. Selector count is close to linear over K=2–8. These counts are tool- and RTL-specific; they are not LUTs, registers, DSPs, BRAMs, watts, MHz, or placed-and-routed timing.

### ECP5-85 implementation

| Resource/estimate | Two registers | Six registers |
|---|---:|---:|
| Logic cells | 3,059 | 2,820 |
| Flip-flops | 163 | 643 |
| 18×18 multipliers | 28 | 28 |
| Block RAM | 0 | 0 |
| Cycle latency | 2 | 6 |
| Initiation interval | 1 | 1 |
| nextpnr estimated maximum | 12.868 MHz | 38.258 MHz |

Both dynamic-operand/weight implementations meet their declared seed-1 constraints (5 and 30 MHz). The deeper scorer is exactly equivalent over 512 CPU-generated vectors under randomized backpressure and improves the tool estimate by 2.97×. It fails a 50 MHz constraint, and neither estimate is vendor sign-off or physical measurement.

### Integrated scenario

All 12 offered packets are delivered with zero drops: six market-data updates plus two orders, two acknowledgements, and two fills. Venue quote arrival times are 1346, 1142, and 1650 ns for source times 0, 100, and 200 ns respectively. Three valid books produce three opportunities. Age and execution-latency penalties rank venue 3→2 first even though venue 1→2 has the largest gross spread. The ten-unit buy fill changes position 4→14 at 3,752 ns, and the sell fill restores it to 4 at 4,286 ns, creating 534 ns of interim exposure. The scorer estimated 1,900 ns completion because its venue-latency term omits request/feedback network traversal; it is therefore a ranking feature, not a calibrated fill-time forecast.

With only four sell units available, cancel-only leaves six units of residual exposure and position 10 at its 534 ns observation boundary; hedging at 99 instead of the intended 104 restores position 4 after 2,686 ns and turns the intended ten-unit gross value into -20 cash flow through 30 units of slippage. A rejected sell leaves ten units and position 14 at its 22 ns observation boundary; its hedge restores position after 2,174 ns, pays 50 units of slippage, and produces -40 cash flow. Cancel-only cash balances are not profits because open inventory has no marked terminal value, and their observation boundaries do not end the open risk.

When the first hedge ACK/fill pair is lost, one retry reconciles at 4,304 ns while venue journaling limits execution to once. A duplicated pair reconciles at 2,792 ns and suppresses two duplicates. Rejection followed by a fallback venue reconciles at 3,792 ns. If all feedback is lost, three requests and six lost messages exhaust the bound at 6,456 ns: the strategy observes position 14 although venue truth is 4. The model reports this uncertainty explicitly instead of issuing another blind hedge.

Two checksummed 54-byte session records replay after restart to position 4 and next sequence 3. A one-record ACK prefix plus the recovered fill tail reaches the same state. A missing sequence leaves position 14 and expected sequence 2; a corrupted payload prevents replay at expected sequence 1. Both failure cases are explicitly operator-escalated rather than applying later state.

### Controlled congestion experiment

| Regime | Quote p99 (ns) | Fabric drops | Valid books | Opportunities |
|---|---:|---:|---:|---:|
| Baseline | 2,158 | 0 | 3 | 3 |
| Lossless queued | 11,486 | 0 | 3 | 0 |
| Finite-buffer overload | 1,042 | 6 | 1 | 0 |

The lossless comparison shows the modeled mechanism requested by the first research question: queueing alone delayed complete quote delivery beyond the 3,000 ns stale threshold, eliminating the baseline signals. Overload prevented reconstruction of two venue books. The overload survivor p99 is lower because dropped observations are absent; this is censoring, not improvement. Each regime has at most six quote samples, so the result is a deterministic case study rather than a production tail estimate or a general congestion law.

### Stage attribution

| Simulated interval | p50 (ns) | p99 (ns) |
|---|---:|---:|
| Source → ingress | 10 | 10 |
| Ingress → spine | 354 | 658 |
| Spine → egress | 364 | 772 |
| Egress → destination | 10 | 10 |
| Destination → decision | 508 | 912 |
| Source → decision | 1,550 | 1,650 |

The fixed scenario's largest p99 interval is synchronization after a packet reaches the destination, followed by the combined spine-processing/downlink interval. Venue books become ready at 1,346, 1,142, and 1,650 simulated ns. Decode, book update, and ranking do not advance the event clock; reporting them as zero describes model semantics, not physical or CPU latency. Stage percentiles are not additive because ranks can select different packets.

### Fixed-point ranking sensitivity

| Width | Top-1 agreement | Top-5 overlap | Pairwise concordance | Saturation rate |
|---:|---:|---:|---:|---:|
| 16 | 0.050781 | 0.153906 | 0.499661 | 1.000000 |
| 32 | 1.000000 | 1.000000 | 0.998519 | 0.051514 |
| 64 | 1.000000 | 1.000000 | 1.000000 | 0.000000 |

The deterministic synthetic workload stresses the production scorer's operation order. Sixteen-bit saturation destroys useful ordering; 32-bit saturation perturbs some lower-ranked pairs without changing top-5 membership; 64-bit results match the wider oracle. Because the scorer has scenario-defined integer scales and no implicit post-multiply rescaling, this is a representable-range experiment rather than a fractional Q-format rounding study.

### Factorial network sensitivity

| Factor comparison | Quote p99 (ns) | Quote drop rate | Opportunity-case rate |
|---|---:|---:|---:|
| 1 vs 2 spines | 37,806 / 25,314 | 20.83% / 20.83% | 68.75% / 68.75% |
| 1 vs 10 Gbit/s | 37,806 / 3,851 | 20.83% / 20.83% | 62.5% / 75.0% |
| 512 vs 8,192-byte buffer | 2,158 / 37,806 | 41.67% / 0% | 50.0% / 87.5% |
| FIFO vs strict priority | 37,806 / 9,134 | 20.83% / 20.83% | 62.5% / 75.0% |
| Cut-through vs store-and-forward | 34,526 / 37,806 | 25.0% / 16.67% | 68.75% / 68.75% |

Strict priority protects queued quotes but remains non-preemptive. The small-buffer p99 is heavily censored by drops, so it cannot be interpreted as a latency improvement. Cut-through likewise trades a lower delivered tail for higher loss in this prefix-forwarding abstraction. Both ECMP seeds produce the same 37,298 ns marginal p99; individual cells remain covered by a deterministic hash, but two seeds are insufficient for distributional routing claims.

## Architectural trade-offs

- Ordered levels support sparse, unbounded prices but allocate and traverse pointer-rich structures; direct addressing improves locality and bounded allocation at the cost of a configured price domain.
- Static ECMP is deterministic and cheap, but cannot react to congestion. Strict priority can protect a class while starving another. Prefix cut-through is analytically transparent but omits flit-level backpressure and late CRC failure.
- A bounded CPU heap avoids sorting all retained candidates when top-K is small, yet the measured workload shows no benefit because opportunity generation dominates.
- Saturating fixed-point arithmetic is deterministic across C++ and RTL and makes overflow visible. The sensitivity workload shows ranking corruption at narrow widths, while wider arithmetic substantially increases generic logic; the result is workload-specific and does not cover fractional Q-format rounding.
- The insertion top-K is compact and easy to verify at small K. Larger K motivates pipelined comparator trees, sorting networks, or hierarchical selection, each requiring a common cycle/resource experiment.

## Limitations

There is no live exchange connectivity, production protocol compatibility, realistic fee/rebate schedule, adverse selection model, clock synchronization, multi-participant concurrency, or empirical profitability evidence. Execution uses deterministic pre-seeded liquidity. Controlled rejection, partial-fill, hedge, feedback-loss, duplicate, bounded-retry, and restart-replay paths exist, but journal bytes remain in memory without fsync or atomic replacement. There is no cancel-on-disconnect, real operator notification, calibrated queue position, or open-inventory valuation. Opportunities and fills are simulated signals.

The network omits endpoint/NIC links, packet payload ownership, dynamic routing, PFC/ECN, TCP congestion control, switch-level multicast, explicit reordering, and calibration against ns-3 or hardware. The integrated scenario is single-instrument and lossless. The factorial grid is deterministic, uses six quotes per cell and two ECMP seeds, and provides no confidence intervals or physical calibration. Current trace points combine spine processing with downlink service, and software callbacks have no simulated duration.

The RTL has one open ECP5 synthesis/place-and-route result but no vendor timing sign-off, power analysis, board test, pin-constrained interface, CDC analysis, formal equivalence, seed sweep, or measured cycle-to-time conversion. CPU timing has 15 samples on one unpinned hosted runner and omits performance counters, memory high-water marks, p99.9, and confidence intervals.

## Future research

1. Extend the completed factorial grid with more ECMP/workload seeds, latency CDFs, interaction contrasts, and ns-3 comparison rather than relying only on marginal summaries.
2. Add explicit decoder, reconstruction, and ranking service models or separately report wall-clock profiles; never add incompatible clock domains into one latency figure.
3. Extend the completed integer-width experiment with explicit Q-format scales, declared rounding modes, and workload-derived ranges before studying fractional precision.
4. Extend the completed two-architecture comparison across implementation seeds and investigate a balanced saturation-reduction tree or additional product registers.
5. Compare sequential, elastic pipelined, comparator-tree, and sorting-network architectures using identical vectors and explicit initiation interval/cycle latency.
6. Implement atomic on-disk journal persistence with crash injection and restart durability tests; keep profitability claims out of scope without market-calibrated execution evidence.
7. Reproduce selected fabric cases in ns-3 and document both agreement and abstraction-driven divergence.

## References

1. Nasdaq, [*Nasdaq TotalView-ITCH 5.0*](https://classic.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHSpecification.pdf).
2. FIX Trading Community, [*Simple Binary Encoding v2.0 RC2*](https://www.fixtrading.org/wp-content/uploads/download-manager-files/Simple-Binary-Encoding-v2-RC2.pdf), 2019.
3. P. Lapukhov, A. Premji et al., [*RFC 7938: Use of BGP for Routing in Large-Scale Data Centers*](https://www.rfc-editor.org/rfc/rfc7938.html), 2016.
4. A. Greenberg et al., [*VL2: A Scalable and Flexible Data Center Network*](https://web.eecs.umich.edu/~mosharaf/Readings/VL2.pdf), SIGCOMM 2009.
5. ns-3 Project, [*Events and Simulator*](https://www.nsnam.org/docs/release/3.44/manual/html/events.html).
6. C. Leber, B. Geib, H. Litz, [*High Frequency Trading Acceleration Using FPGAs*](https://doi.org/10.1109/FPL.2011.64), FPL 2011.
7. C. Wolf, J. Glaser, [*Yosys—A Free Verilog Synthesis Suite*](https://clifford.at/wp-content/uploads/2026/12/clifford-archiv-83-yosys-austrochip2013.pdf), Austrochip 2013.
8. D. Shah et al., [*Yosys+nextpnr: an Open Source Framework from Verilog to Bitstream for Commercial FPGAs*](https://arxiv.org/abs/1903.10407), 2019.
9. T. Bray, [*RFC 8259: The JavaScript Object Notation Data Interchange Format*](https://www.rfc-editor.org/rfc/rfc8259.html), 2017.
