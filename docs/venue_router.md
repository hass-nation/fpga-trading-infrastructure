# Multi-venue exchange routing

The exchange layer registers each venue explicitly, then registers instrument routes
with independent tick size, lot size, self-trade policy, quantity limit, and
notional limit. The same instrument may be listed at multiple venues, and each
venue may list multiple instruments.

```cpp
exchange::VenueRouter router;
router.add_venue(1);
router.add_instrument({1, 7}, {5, 10, exchange::SelfTradePolicy::cancel_aggressor});
auto result = router.submit({1, 7}, {1, 100, 10, 42, exchange::Side::buy});
auto quote = router.quote({1, 7});
```

Order IDs and book sequences are scoped to the pair (venue, instrument).
The routing result carries that pair, lifecycle state, remaining quantity,
fills and local sequence. A rejection reason distinguishes unknown venues,
unknown instruments, unknown live orders, and invalid orders. An accepted
IOC/FOK may be cancelled with no fills: accepted and filled are not synonyms.
Invalid registrations throw; invalid commands report rejections. Routes are
never created on lookup or submission.

The router has two ordered-map lookups (venue, instrument), followed by the
existing price-time book. It does not rank venues or implicitly reroute orders.
Quotes aggregate the resting quantities at the best prices; empty sides are
represented explicitly. Aggregation is linear in orders at the best level
and detects signed overflow rather than publishing a wrapped quantity.
This is an on-demand view, not a continuously maintained cached BBO.

The deterministic end-to-end scenario seeds all three venue books, generates
its wire quotes from those same books, then routes orders by both venue and
instrument. After execution it checks affected best-level quantities and
the untouched third venue. Feed message sequences are separate from local
matching-engine sequences. Existing scenario JSON remains unchanged.

Verification: the venue router test checks route registration, tick/lot/risk
limits, duplicate IDs, unknown routes, all three self-trade policies, FIFO,
amend/cancel isolation, aggregate overflow, and 12,000 seeded commands
across six independently configured routes. It compares each routed command
and all six quotes to direct books, isolating router correctness from matching
engine correctness (the matching engine has separate independent oracle tests).

Limitations: single-threaded, in-memory simulator; no dynamic delisting,
cross-venue atomic order transaction, asynchronous command transport inside
the router, authentication, or production risk controls. No hardware or
network latency measurements are implied.
