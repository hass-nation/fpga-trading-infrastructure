# Discrete-event network model

Simulation time is unsigned integer nanoseconds. Events are ordered by `(time, insertion_sequence)`, so simultaneous callbacks execute deterministically and callbacks may safely schedule more work at the current timestamp. Scheduling into the past and time overflow are rejected.

The unidirectional link model serializes a packet at `ceil(bytes * 8 * 1e9 / bits_per_second)` nanoseconds. The finite byte buffer counts packets waiting or currently transmitting; excess packets are tail-dropped. Counters expose accepted packets/bytes, drops, serialized busy time, and peak queued bytes.

FIFO and non-preemptive strict-priority output scheduling are supported. Once transmission begins it is never interrupted; strict priority selects the lowest traffic-class value among waiting packets, with insertion sequence as a deterministic tie-breaker. The regression locks the order `active low priority → queued high priority → queued low priority`.

Store-and-forward delivers after full serialization plus propagation. Parameterized cut-through delivers after a configured prefix has serialized plus propagation, while the output remains busy until the complete frame serializes. This is a deliberate packet-level approximation: it does not simulate flits, CRC failure discovered after forwarding, or downstream backpressure propagating into an in-flight frame.

The analytical link regression uses two 100-byte packets on a 1 Gb/s link with 50 ns propagation. Serialization is 800 ns per packet, so arrivals must occur at 850 ns and 1650 ns. A 250-byte buffer accepts those two packets and drops a third simultaneous packet.

`LeafSpineFabric` constructs directed uplinks and downlinks for every leaf/spine pair. Hosts map deterministically to leaves. A stable integer mixing function hashes the flow ID and endpoint pair onto a spine, avoiding implementation-defined `std::hash` behavior. The model applies leaf, spine, and destination-leaf processing delays and records source, ingress-leaf, spine, egress-leaf, and destination timestamps per packet.

The fabric regression sends a 100-byte packet across two 1 Gb/s links with 50 ns propagation and 10 ns processing at each switch stage. Its expected delivery is `10 + 800 + 50 + 10 + 800 + 50 + 10 = 1730 ns`. A synchronized three-packet microburst on one ECMP flow validates tail drop and peak queue occupancy.

Traffic utilities schedule synchronized many-to-one incast and finite periodic background streams. They use explicit packet counts, start times, intervals, IDs, flow IDs, endpoints, sizes, and traffic classes so experiments remain deterministic.

Transport experiments provide three intentionally bounded models:

- UDP submits once and records delivery without acknowledgement or retransmission.
- `SimplifiedTcp` is stop-and-wait ARQ with a fixed retransmission timeout, data/ACK packets, and a bounded retry count. It is not a TCP congestion-control, receive-window, byte-stream, delayed-ACK, or fast-retransmit model.
- `CreditTransport` limits concurrent messages with receiver-returned credits. A dropped message does not return a credit; there is no RDMA loss recovery, PFC, ECN, or congestion-control model.

Multicast currently performs deterministic source replication into unicast fabric packets. This exercises distribution fan-out and congestion but does not claim switch-level multicast replication efficiency.

`configs/leaf_spine_baseline.cfg` is a strict line-oriented machine-readable topology file. Duplicate, unknown, malformed, and invalid enum fields are rejected by `load_fabric_config`; values specify topology size, link rate, delays, buffers, queue discipline, switching mode, and cut-through prefix.

Current limitations are explicit: links are unidirectional; endpoint access links, switch-replicated multicast, and explicit packet reordering are not implemented yet. Strict priority can starve lower classes. Cut-through is a prefix-timing approximation. ECMP is static per flow and does not react to congestion. Transport models are experimental abstractions, not protocol-compliant TCP or RDMA implementations. No claim is made that this model captures physical-layer or NIC behavior.
