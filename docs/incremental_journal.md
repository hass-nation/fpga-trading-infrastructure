# Incremental durable feedback journal

`trading/append_journal.hpp` adds a single-writer POSIX append path compatible
with the existing 54-byte little-endian CRC32 feedback records. The snapshot
API remains available for atomic wholesale checkpoint replacement; do not use
it on a path while an append writer owns that path.

## Use

```cpp
trading::AppendFeedbackJournal journal(path);
auto next = journal.next_sequence();
// After receiving and validating feedback with sequence == next:
journal.append(feedback);
// Only after success may the caller acknowledge durable acceptance.
```

Opening scans existing complete records, validating their checksums and
contiguous sequence numbers beginning at 1. It rejects non-regular files,
sequence gaps, byte budgets exceeded and complete corrupt frames. Each append
encodes exactly one record and writes 54 logical bytes, then calls fsync
before returning. Reopening is O(n) in records; an individual append does
not reread or rewrite the prefix. No throughput or latency claims follow
from this logical write-volume comparison.

A partial terminal record is rejected by default. Explicit
`JournalTailPolicy::truncate_partial` can discard only the incomplete
terminal bytes after all complete records validate. The truncation is synced
before opening succeeds, and its byte count is exposed to the caller. This is
an operator-controlled recovery decision, not automatic corruption repair.
Reconcile the discarded feedback with the upstream source before resuming.
A complete frame with a bad checksum is always fatal.

Failures after the append begins are ambiguous: a record may be present even
if the operation throws. The writer then refuses more appends. Close it,
reopen, validate the durable prefix and reconcile upstream sequence before
retrying. Startup syncs both file and parent directory, including newly
created files. The caller remains responsible for exclusive ownership of the
path and for rebuilding the execution tracker from the recovered records.

## Verification and limits

The existing execution-session --verify target covers incremental replay,
sequence rejection, byte limits, 128 appends, every nonempty partial-frame
length (1–53), strict versus explicit repair, checksum rejection, a sequence
gap with a valid checksum, process exit after fsync, and ambiguous-write retry
rejection. It also retains the existing snapshot crash tests.

This is deliberately a local POSIX filesystem research prototype, not a
production WAL: no concurrent writers, cross-process locking, compaction,
replication, power-cut qualification, or automatic upstream retransmission.
The process-exit experiment demonstrates process restart behavior, not
storage-controller or filesystem durability under sudden power loss.
