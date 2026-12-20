# End-to-end deterministic scenario

`end_to_end_scenario` composes production components from three layers rather than reproducing their logic in a test harness:

1. Three venues emit bid and ask updates through the fixed 38-byte little-endian market-data codec and an independent sequence tracker per feed.
2. Six encoded updates traverse the leaf–spine fabric as packets. Serialization, propagation, switch processing, ECMP selection, queueing, and delivery timestamps therefore use the network simulator.
3. Complete two-sided quotes enter `MarketState`; the CPU `Prioritizer` applies position, displayed-liquidity, staleness, execution-latency, and top-K rules at decision time 1,650 ns.
4. The best opportunity becomes two IOC orders sent through the fabric to venue-specific `exchange::Book` matchers. Separate acknowledgement and fill packets return to the strategy host.
5. `ExecutionTracker` validates lifecycle ordering and overfill bounds. Each received fill updates both its position ledger and `MarketState`.

Run and validate the versioned JSON report with:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target end_to_end_scenario
./build/end_to_end_scenario --verify > end_to_end.json
python3 scenario/validate_output.py end_to_end.json
```

The built-in verification additionally requires two accepted acknowledgements, two ten-unit fills, an interim position change, and final position reconciliation. The Python validator independently checks the same cross-leg invariants. CI compares the artifact semantically with `scenario/reports/ci_baseline.json`.

Source timestamps are retained when packets arrive, so the scorer sees quote age caused by the simulated schedule and network. In this scenario the age and execution-latency penalties intentionally make the highest raw-spread pair rank below fresher alternatives. This is useful integration evidence, not a claim that these weights are suitable for trading.

## Scope and limitations

The buy fill arrives at 3,752 ns and moves position from 4 to 14; the sell fill arrives at 4,286 ns and restores position to 4. Thus this one schedule exposes the strategy directionally for 534 simulated ns. The scorer's 1,900 ns estimated completion excludes request/response network traversal and is not a fill-time predictor.

The scenario is fixed, lossless, and single-instrument with pre-seeded liquidity. It has no partial fills, rejection path, cancel/replace, legging policy, message-loss recovery, queue-position model, adverse selection, market impact, production protocol, synchronized clocks, or hardware datapath. Callback-captured payloads and integer profits remain simulation constructs, not executable prices or returns.
