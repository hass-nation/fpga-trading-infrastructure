# Reliable execution and durable feedback

The previous recovery experiment cached matching results in two ad hoc maps
and derived every fill message ID from the client order ID. A single command
that matched more than one resting order could therefore lose valid fills
during duplicate suppression.

`trading/reliable_execution.hpp` composes the registered venue/instrument
router, the execution tracker and append-only feedback journal.

## Venue session

`IdempotentVenueSession` assigns one stable acknowledgement ID and a distinct
ID to every fill in a response. The complete response is cached by client
order ID. A repeat with identical venue, instrument, side, price and quantity
returns the original response without touching the book. A repeat with a
different payload is rejected; a previously rejected order remains rejected.
Acceptance means the command was accepted, not necessarily filled. It
converts the strategy order to a limit IOC; the experimental rejection flag
is a fault injection, not a command parameter.

The cache and ID allocator are in memory for a single venue service lifetime.
An exception after command execution begins poisons the session because its
result may be ambiguous. A fresh venue service needs a separate durable
command/response recovery mechanism before it can offer the same guarantees.

## Client receiver

`DurableExecutionReceiver` is constructed from a caller-retained checkpoint
of initial positions and registered order intents, and a journal path.
The checkpoint must precede all journal feedback. On opening, the receiver
replays contiguous journal records, validates message identity and restores
the tracker and deduplication index. New intents registered during a run must
be retained by the caller before submitting them to the venue.

For each incoming notice:
1. Reject a conflicting reuse of an existing message ID; exact retransmission
   is ignored, even if the new network arrival time is different.
2. Apply the notice to a staged tracker to validate acknowledgement order,
   remaining quantity, limit price, and position overflow.
3. Append the unique notice with the next local sequence and original receive
   timestamp, then fsync.
4. Publish the staged tracker only after persistence returns successfully.

The journal sequence orders accepted client feedback; it is not a venue
transport sequence or proof that every venue response has been delivered.
If validation fails or persistence yields an ambiguous outcome, stop
accepting feedback and reopen/reconcile from the durable prefix. The receiver
uses an O(n) tracker copy per new notice to make validation non-mutating;
it is a correctness experiment, not a measured low-latency path.

## Evidence

Both the leg-risk and execution-recovery network scenarios now route through
registered venue/instrument books. The recovery experiment uses the reusable
venue session and a real temporary disk feedback journal. Existing JSON outputs
are unchanged.

The reliable execution regression verifies multiple fills with distinct IDs,
changed-payload retries, rejection caching, exact duplicate suppression,
cross-venue position reconciliation, conflicting feedback, invalid limit
prices, fill-before-ack rejection, exhausted journal budget, wrong checkpoint
and corrupted journal rejection. A forked client exits immediately after
fsync of the first partial fill; the parent reopens its journal, retransmits
the original cached venue response, and restores the missing fill without
executing the order again. An injected exception after sync exercises the
same ambiguous-commit boundary.

Limitations: single-writer, local POSIX filesystem, surviving in-memory
venue service, externally retained order intents and positions, no durable
venue command log, no automatic detection of a completely missing notice,
no cross-venue atomic execution or physical power-cut qualification.

For the follow-on durable venue and intent-checkpoint implementation, see [Deterministic exchange and client restart](durable_exchange.md).
