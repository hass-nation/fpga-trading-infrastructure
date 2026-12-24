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
