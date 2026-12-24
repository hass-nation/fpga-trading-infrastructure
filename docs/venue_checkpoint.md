# Venue journal checkpoints

`DurableVenue::checkpoint()` atomically replaces the replay log with a
serialized snapshot. Reopening the venue reconstructs the books, cached
execution responses, command identity map and next execution-message ID,
then replays only commands appended after the checkpoint seal.

The original version-one journal remains readable; checkpoints use additional
event tags, so older binaries cannot read a checkpointed log. No separate
checkpoint file is required. The replacement is written in the same directory,
synced, renamed over the old log, and followed by a parent-directory sync.
A failed replacement poisons the writer; close and reopen it before further use.
One writer must own the journal and callers must serialize checkpointing with
submissions. No concurrent or multi-process writer coordination is provided.

The snapshot preserves per-route configuration, risk settings, book sequence
numbers, historical order IDs, price-level FIFO, and the exact cached ack and
fill messages. Historical IDs are packed eight per frame; fills are packed
four per frame. Counts, padding, CRCs, response sequences and a terminal seal
are checked during recovery. A missing or corrupted seal is rejected, even
when incomplete-tail truncation is enabled. After a checkpoint, the original
journal's historical event ordering is no longer retained as an audit log.

## Reproduce the benchmark

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target replay_checkpoint_benchmark
./build/replay_checkpoint_benchmark --commands 2000 --warmup 2 --samples 9
ctest --test-dir build --output-on-failure -R venue_checkpoint_test
```

The benchmark creates equivalent full and checkpointed logs with deterministic
mixed fills, empty IOCs, and rejected orders across two venues. Each timed
sample opens a venue, validates its quotes and replays two cached responses.
JSON reports journal bytes, replayed commands, checksums, and raw wall-clock
samples with percentile summaries. It measures host recovery with warmed
filesystem caches, not cold-disk latency, FPGA latency, or power-loss behavior.
CI publishes a smaller workload as a separate benchmark artifact.

## Limits

Checkpointing bounds matching-engine replay to the suffix but is not a
constant-space retention scheme: deduplication identities and complete cached
responses grow with command history. The checkpoint may exceed an original log
for small workloads; temporary disk capacity must accommodate both generations.
Application-level process crash tests exercise before-sync, after-sync and
after-rename interruption, not actual storage-controller power failures.
The client intent/feedback journal is unchanged. Future milestones should
compact that journal and define an explicit, protocol-safe retention policy
before discarding historical identities.
