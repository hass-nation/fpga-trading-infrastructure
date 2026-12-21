# Durable execution-session replay

Execution feedback is encoded as fixed 54-byte little-endian records: a 50-byte payload followed by CRC32. Records carry monotonic session sequence, globally scoped message ID, ACK/fill kind, client order ID, payload fields, and receipt time. The session applies only the exact next sequence and feeds accepted records into the existing execution tracker.

| Case | Persisted records | Result | Position | Next sequence |
| --- | ---: | --- | ---: | ---: |
| Complete journal replay after restart | 2 | healthy | 4 | 3 |
| ACK replay plus recovered fill tail | 1 | healthy | 4 | 3 |
| Sequence 2 missing | 1 | operator escalated | 14 | 2 |
| Journal payload corrupted | 2 | operator escalated | 14 | 1 |

Replay reconstructs the fill-driven position from the known initial state and registered order. A gap or checksum failure transitions the session to uncertain; no further feedback is applied until the example explicitly escalates it. This is fail-closed state handling, not automated reconciliation.

The byte vector stands in for durable storage and is independently checksummed per record, but the repository does not yet implement fsync semantics, atomic file replacement, segment rotation, encryption, cross-process locking, schema migration, or real operator notification. Orders must be reconstructed before feedback replay, and CRC32 detects accidental corruption rather than malicious modification.
