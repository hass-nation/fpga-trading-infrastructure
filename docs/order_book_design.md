# Order-book design trade-offs

The production-path baseline uses `std::map<price, std::list<Order>>` plus a hash index from ID to list iterator. Price discovery and new-level creation are `O(log P)`, matching at the best level is `O(1)` per fill, and indexed cancellation is expected `O(1)` lookup plus `O(log P)` level lookup. List iterators remain stable, but every order is separately allocated and pointer chasing harms cache locality.

The independent oracle uses a deque and linear scans. Insertion is amortized `O(1)` and storage is denser, but best-price discovery and cancellation are `O(N)`. It is intentionally unsuitable for latency-sensitive workloads: its different structure makes shared implementation defects less likely during differential testing.

A flat sorted level vector improves iteration locality and can avoid tree-node overhead, but inserting or removing a price level is `O(P)` and ID-to-order references need care when storage moves. This is attractive when the tick range is narrow and the active level set changes slowly.

A direct-addressed tick ladder gives `O(1)` price-level access and can use intrusive pooled FIFO nodes. Its memory is proportional to the configured price range rather than active levels, so it is appropriate only with bounded instrument-specific ranges. A configurable slab pool would remove steady-state per-order allocation and improve locality, but needs explicit capacity/exhaustion semantics and is the next optimized-book experiment.

`PooledBook` implements that experiment: preallocated contiguous nodes form intrusive FIFO lists inside a direct-addressed tick ladder. Node allocation and indexed cancellation are `O(1)` without steady-state order-node allocation. Best-price discovery uses a hierarchical occupancy bitmap, descending one word per layer; updates propagate only when a word transitions between empty and nonempty. Exhaustion throws explicitly rather than allocating from the heap.

`order_book_benchmark` compares the tree/list book with the linear oracle on identical seeded order streams and emits JSON. Wall-clock results are environment-specific; the executable does not label them as hardware latency or FPGA performance.

## Atomic validation and fill-or-kill

A rejected amendment must leave the original order, FIFO position, historical ID ownership and exchange sequence unchanged. The replacement is risk-validated before the old order is removed. A valid size reduction preserves priority; a valid reprice or increase loses it. This guarantee covers input/risk validation failures, not allocation failures or process crashes.

FOK preflight follows the same price-time order and self-trade prevention rules as execution. With cancel-aggressor, encountering one's own order before the requested quantity is filled makes FOK impossible; with cancel-resting, those orders contribute no executable quantity. Failed FOK changes no resting orders and emits no fills, but consumes its incoming order ID and increments the command sequence. The scan subtracts from remaining demand rather than accumulating available quantity, avoiding signed overflow when many large resting quantities exist.

The matching atomicity regression target checks invalid amendments, FIFO, both sides and all three STP policies against an independent speculative matching oracle in 9,000 deterministic randomized FOK cases, plus a maximum-int64 liquidity case. It adds no wall-clock performance claim.
