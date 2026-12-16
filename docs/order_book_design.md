# Order-book design trade-offs

The production-path baseline uses `std::map<price, std::list<Order>>` plus a hash index from ID to list iterator. Price discovery and new-level creation are `O(log P)`, matching at the best level is `O(1)` per fill, and indexed cancellation is expected `O(1)` lookup plus `O(log P)` level lookup. List iterators remain stable, but every order is separately allocated and pointer chasing harms cache locality.

The independent oracle uses a deque and linear scans. Insertion is amortized `O(1)` and storage is denser, but best-price discovery and cancellation are `O(N)`. It is intentionally unsuitable for latency-sensitive workloads: its different structure makes shared implementation defects less likely during differential testing.

A flat sorted level vector improves iteration locality and can avoid tree-node overhead, but inserting or removing a price level is `O(P)` and ID-to-order references need care when storage moves. This is attractive when the tick range is narrow and the active level set changes slowly.

A direct-addressed tick ladder gives `O(1)` price-level access and can use intrusive pooled FIFO nodes. Its memory is proportional to the configured price range rather than active levels, so it is appropriate only with bounded instrument-specific ranges. A configurable slab pool would remove steady-state per-order allocation and improve locality, but needs explicit capacity/exhaustion semantics and is the next optimized-book experiment.

`PooledBook` implements that experiment: preallocated contiguous nodes form intrusive FIFO lists inside a direct-addressed tick ladder. Node allocation and indexed cancellation are `O(1)` without steady-state order-node allocation. Best-price discovery currently scans the configured tick range, `O(P)` worst case; a bitset summary or hierarchical bitmap is the natural next optimization. Exhaustion throws explicitly rather than allocating from the heap.

`order_book_benchmark` compares the tree/list book with the linear oracle on identical seeded order streams and emits JSON. Wall-clock results are environment-specific; the executable does not label them as hardware latency or FPGA performance.
