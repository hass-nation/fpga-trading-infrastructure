# Deterministic exchange and client restart

The durable client feedback receiver previously depended on an in-memory
venue response cache and caller-retained order intents. The new path in
`trading/durable_exchange.hpp` persists the venue's initial configuration,
resting liquidity, executed commands and response seals, alongside client
initial positions, command intents and the existing feedback journal.

## Log format and boundaries

`ReplayLog` writes fixed 92-byte versioned frames: magic/version, contiguous
sequence, event tag, eight little-endian 64-bit fields and CRC32. It uses a
bounded POSIX append-and-fsync path. Initialization persists the configured
venues, per-instrument matching/risk settings, and seed orders, followed by
a checkpoint seal; only resting limit GTC seed orders are permitted.
An unsealed checkpoint refuses startup (initialization is not resumable).
A client checkpoint similarly records initial positions and a seal.
The same file cannot be passed as both a venue and a client log.

1. Sync the immutable client intent before it can be submitted.
2. Sync the venue command before applying it to the in-memory matching book.
3. Execute the deterministic limit IOC and cache the response, including
   the original stable acknowledgement and distinct fill IDs.
4. Sync a response seal containing command ID, acceptance, notice count and
   a deterministic 64-bit fingerprint of the canonical feedback fields.
   The full response is regenerated, not stored verbatim.
5. Client validates each unique feedback message and syncs its journal
   before publishing the resulting position.

If the exchange crashes after step 2, restarting reconstructs a fresh router
from the persisted initial checkpoint and replays all durable commands in
sequence. Existing response seals must match the regenerated response. A
final command without a response seal is replayed and sealed before the
service can send any response. Repeated client IDs with identical payload
return the reconstructed cached outcome, never a second match against an
already reconstructed book. Conflicting IDs are rejected.

If the client crashes after step 1 or loses feedback, it rebuilds positions
and registered orders from the intent log and feedback journal. Reconciliation
resends only recorded intents to the recovered venue; the receiver ignores
identical prior notices and applies missing notices. The original received
timestamp is preserved for already committed feedback.

Strict mode rejects a short terminal frame. Explicit partial-tail repair
discards only incomplete trailing bytes after all complete records validate;
complete checksum or response-fingerprint errors remain fatal. Repair
requires operator approval and resubmission/reconciliation of any potentially
lost upstream information. A failed append with an ambiguous effect poisons
the live endpoint until it is reopened.

## Verification

`durable_exchange_test` runs actual fork/exit injections after intent sync,
venue command sync, response seal sync and client partial-fill sync. It
restarts both endpoints, compares stable response IDs, checks cross-venue
positions and resting liquidity, and verifies that rejected commands remain
rejected. It exercises all 91 partial response-frame lengths, a partial
command, partial client intent and feedback tails, complete corruption,
semantic fingerprint mismatch, wrong log domain, incomplete checkpoint,
capacity limits and fail-closed ambiguous writes. The existing
execution-recovery network experiment now uses this complete durable path
without changing its checked JSON.

Run `ctest --test-dir build -R durable_exchange_test --output-on-failure`
after the usual CMake build.

## Limits

This is a single-writer, deterministic simulator for a fixed initial
checkpoint and limit IOC commands, not a replicated or production exchange.
It requires trusted, matching log paths and the same deterministic matching
semantics on recovery; the CRC and response fingerprint are corruption
checks, not cryptographic authentication. It does not represent arbitrary
external book mutations, dynamic listings or real venue retransmission
protocols. Journal growth and replay cost are linear, with no compaction.
Tests demonstrate process crashes, not sudden power loss or FPGA latency.

See [venue journal checkpoints](venue_checkpoint.md) for atomic compaction and recovery benchmarks.

## Client feedback compaction

`DurableClient::checkpoint()` atomically replaces an existing feedback log with
a versioned packed prefix and leaves the intent journal untouched. Each notice
retains its message ID, order ID, kind, accepted flag, price, quantity and arrival
timestamp. Its original consecutive sequence is implicit in the packed prefix;
new appended notices retain the original 54-byte framing and sequence numbers.
The 24-byte header includes the prefix count, payload CRC and header CRC.
The packed payload uses 42 bytes per notice, versus 54 in the original journal.
Small logs and already compacted logs are not rewritten unless smaller.

The file is replaced using a same-directory temporary, file fsync, atomic
rename and directory fsync; a failed write poisons the receiver. Recovery
accepts legacy logs and packed logs, rejecting corrupt headers, corrupt
payloads, and incomplete packed prefixes even in tail repair mode. Only a short
ordinary suffix frame can be explicitly truncated. The intent file is unchanged
so no cross-file generation switch is required. Original feedback is decoded
once during recovery instead of scanning and decoding again.

This is lossless feedback-history compaction, not a constant-space state
snapshot: all intent and notice history is retained and applied on restart.
The original duplicate-count metric remains session-local. Older binaries
cannot read the packed format. One serialized writer and trusted local POSIX
storage are required. Process crash tests do not prove physical power-loss
durability. A future retention protocol needs explicit order-completion and
venue acknowledgement semantics before historical IDs may be discarded.

Reproduce the host recovery benchmark:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target client_checkpoint_benchmark client_checkpoint_test
ctest --test-dir build -R client_checkpoint_test --output-on-failure
./build/client_checkpoint_benchmark --orders 2000 --warmup 2 --samples 9
```

The benchmark opens equivalent journals with a pre-registered tracker, checks
positions and duplicate handling, and reports warm-cache host timings and bytes.

## Explicit venue retirement watermarks

`client.retire_through(venue, inclusive_order_id)` is an opt-in monotonic
watermark for the single logical client/venue pair, not a time-based TTL.
Every known intent at or below the new watermark must have an exact matching
cached venue response and complete durable feedback, including rejected and
partially filled terminal IOC commands. Unsent intents or missing/conflicting
feedback prevent retirement. Client and venue must use the same identity
namespace and must never reuse or allocate new order IDs at or below the
watermark (including previously unused IDs).

The client first validates all responses, persists a checksummed watermark
record with a notice count and deterministic fingerprint, and only then
persists the venue watermark. A crash between these records leaves the client
ahead; reconciliation verifies the remaining venue cache and completes the
retirement before resending higher IDs. A venue ahead of the client is rejected.
If feedback protected by the client watermark is absent or changed on restart,
recovery fails closed. The fingerprint detects accidental inconsistency, not
malicious tampering. Both journals must remain durable; restoring an unrelated
or stale independent backup is not a supported recovery protocol.

Venue retirement immediately removes cached responses for retired IDs.
Checkpointing then omits non-live retired historical IDs from book snapshots
and preserves the monotonic execution message counter, including gaps left by
retired responses. Retrying a retired order is rejected without execution.
Live seed IDs remain preserved. Client reconciliation skips retired intents;
the client retains its full intent and notice archives (packed feedback is
supported), so this bounds venue history for regularly retired IDs, **not**
total system storage or client replay. The caller must choose an appropriate
watermark; the service never automatically expires orders. If journal budget
prevents the second phase, compact the venue and retry reconciliation.
Clients and venues are single-writer and must use compatible upgraded binaries
once retirement records exist. Outstanding references to cached command
responses must not be used after retirement.

`retention_test` covers out-of-order IDs, message ID gaps, empty caches,
incomplete feedback, retired-ID reuse, missing protected feedback, restart,
compaction and four process termination boundaries across both journals.
