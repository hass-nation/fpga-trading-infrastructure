# Discrete-event network model

Simulation time is unsigned integer nanoseconds. Events are ordered by `(time, insertion_sequence)`, so simultaneous callbacks execute deterministically and callbacks may safely schedule more work at the current timestamp. Scheduling into the past and time overflow are rejected.

The initial unidirectional link model serializes a packet at `ceil(bytes * 8 * 1e9 / bits_per_second)` nanoseconds and delivers it after serialization plus propagation. Back-to-back packets serialize FIFO. The finite byte buffer counts packets waiting or currently transmitting; excess packets are tail-dropped. Counters expose accepted packets/bytes, drops, serialized busy time, and peak queued bytes.

The analytical regression uses two 100-byte packets on a 1 Gb/s link with 50 ns propagation. Serialization is 800 ns per packet, so arrivals must occur at 850 ns and 1650 ns. A 250-byte buffer accepts those two packets and drops a third simultaneous packet.

Current limitations are explicit: links are unidirectional, queue discipline is tail-drop FIFO, and packet objects, switches, routing, cut-through behavior, multicast, and transport feedback are not implemented yet. No claim is made that this model captures physical-layer, NIC, or full TCP behavior.
