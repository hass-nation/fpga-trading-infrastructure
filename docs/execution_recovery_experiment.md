# Bounded execution-feedback recovery

This experiment starts after a failed sell leg, with the strategy observing position 14 instead of its target 4. Hedge requests and all feedback traverse the leaf-spine fabric. The venue journals each client order ID: a retry returns the original result and never executes the hedge twice. Feedback message IDs pass through a reusable deduplicator before the execution tracker.

| Schedule | Requests | Venue executions | Lost feedback | Duplicates suppressed | Result | Completion (ns) |
| --- | ---: | ---: | ---: | ---: | --- | ---: |
| First ACK/fill pair lost, retry succeeds | 2 | 1 | 2 | 0 | reconciled | 4,304 |
| ACK/fill pair duplicated | 1 | 1 | 0 | 2 | reconciled | 2,792 |
| Primary hedge rejected, fallback succeeds | 2 | 1 | 0 | 0 | reconciled | 3,792 |
| Every ACK/fill pair lost | 3 | 1 | 6 | 0 | retry bound exhausted | 6,456 |

The exhaustion case is intentionally uncomfortable: the venue executed once and its actual position is 4, while the strategy still observes 14 because no feedback arrived. Sending more blind hedges would risk reversing the exposure. The safe result is an explicit uncertain state after three attempts, not a fabricated reconciliation.

Loss is injected at the application-feedback boundary after network delivery, so fabric drops remain zero. This separates message recovery from queue-loss experiments but does not model a real session protocol, durable cross-process journal, sequence-based gap request, crash recovery, cancel-on-disconnect, or operator intervention. Retry timing is sequential and deterministic rather than a calibrated venue timeout.
