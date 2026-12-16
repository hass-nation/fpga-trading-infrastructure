# Multi-venue opportunity prioritization

Prices, quantities, fees, positions, weights, and scores are signed 64-bit fixed-point integers. A scenario defines the implied scale; the engine never converts binary floating point into trading values. All optimized arithmetic uses portable checked addition, subtraction, and multiplication with signed saturation and an explicit `saturated` flag.

Each venue/instrument top of book is accepted only with the next sequence number. A gap invalidates that stream until an explicit snapshot recovery. Quotes from the future and quotes older than `stale_after_ns` are excluded.

For each ordered buy/sell venue pair on the same instrument, executable quantity is bounded by displayed ask and bid liquidity, the per-opportunity maximum, and both long and short position headroom. An opportunity requires a positive cross and positive expected profit after fixed per-unit venue fees.

The configurable score is:

`gross_profit × gross_weight − fees × fee_weight + quantity × liquidity_weight − |position| × quantity × inventory_weight − max_quote_age × age_weight − combined_execution_latency × latency_weight`

Rank order is descending score, net profit, and quantity, followed by ascending buy venue, sell venue, and instrument. Opportunities carry estimated completion and expiry timestamps. The optimized implementation maintains a bounded worst-first heap and costs `O(B² log K)` for `B` books. The correctness reference enumerates all pairs, computes with independently checked long-double intermediates, and stable-sorts all candidates, costing `O(B² log B²)`.

Tests cover fees, liquidity, position headroom, stale/future quotes, gap invalidation/recovery, latency and age scoring, expiry, deterministic ties, saturation, malformed quotes, and 500 seeded differential scenarios. The benchmark emits JSON for identical 32-venue/four-instrument workloads.

These are simulated cross-venue opportunities. They do not represent executable real-world profit: fills, queue position, adverse selection, venue rules, clock synchronization, market impact, and production connectivity are not modeled.
