# Discrete-event network model

Simulation time is unsigned integer nanoseconds. Events are ordered by `(time, insertion_sequence)`, so simultaneous callbacks execute deterministically and callbacks may safely schedule more work at the current timestamp. Scheduling into the past and time overflow are rejected.

The initial unidirectional link model serializes a packet at `ceil(bytes * 8 * 1e9 / bits_per_second)` nanoseconds and delivers it after serialization plus propagation. Back-to-back packets serialize FIFO. The finite byte buffer counts packets waiting or currently transmitting; excess packets are tail-dropped. Counters expose accepted packets/bytes, drops, serialized busy time, and peak queued bytes.

The analytical link regression uses two 100-byte packets on a 1 Gb/s link with 50 ns propagation. Serialization is 800 ns per packet, so arrivals must occur at 850 ns and 1650 ns. A 250-byte buffer accepts those two packets and drops a third simultaneous packet.

`LeafSpineFabric` constructs directed uplinks and downlinks for every leaf/spine pair. Hosts map deterministically to leaves. A stable integer mixing function hashes the flow ID and endpoint pair onto a spine, avoiding implementation-defined `std::hash` behavior. The model applies leaf, spine, and destination-leaf processing delays and records source, ingress-leaf, spine, egress-leaf, and destination timestamps per packet.

The fabric regression sends a 100-byte packet across two 1 Gb/s links with 50 ns propagation and 10 ns processing at each switch stage. Its expected delivery is `10 + 800 + 50 + 10 + 800 + 50 + 10 = 1730 ns`. A synchronized three-packet microburst on one ECMP flow validates tail drop and peak queue occupancy.

Current limitations are explicit: links are unidirectional; forwarding is store-and-forward; queue discipline is tail-drop FIFO; endpoint access links, cut-through behavior, multicast, packet reordering, and transport feedback are not implemented yet. ECMP is static per flow and does not react to congestion. No claim is made that this model captures physical-layer, NIC, or full TCP behavior.
