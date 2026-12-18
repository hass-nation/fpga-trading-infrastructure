# End-to-end deterministic scenario

`end_to_end_scenario` composes production components from three layers rather than reproducing their logic in a test harness:

1. Three venues emit bid and ask updates through the fixed 38-byte little-endian market-data codec and an independent sequence tracker per feed.
2. Six encoded updates traverse the leaf–spine fabric as packets. Serialization, propagation, switch processing, ECMP selection, queueing, and delivery timestamps therefore use the network simulator.
3. Complete two-sided quotes enter `MarketState`; the CPU `Prioritizer` applies position, displayed-liquidity, staleness, execution-latency, and top-K rules at the final simulation time.

Run and validate the versioned JSON report with:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target end_to_end_scenario
./build/end_to_end_scenario --verify > end_to_end.json
python3 scenario/validate_output.py end_to_end.json
```

The built-in verification checks packet and decoder counts, feed sequence state, positive modeled delivery latency, valid reconstructed books, opportunity count, and deterministic best-ranked venue pair. The Python validator independently parses the artifact and checks its schema and core invariants. CI compares it semantically with `scenario/reports/ci_baseline.json` and publishes the report as `end-to-end-scenario`.

Source timestamps are retained when packets arrive, so the scorer sees quote age caused by the simulated schedule and network. In this scenario the age and execution-latency penalties intentionally make the highest raw-spread pair rank below fresher alternatives. This is useful integration evidence, not a claim that these weights are suitable for trading.

## Scope and limitations

The scenario is fixed and single-instrument. Packet payload bytes are captured by the delivery callback because the current fabric packet type records metadata rather than owning a payload. Feeds contain one bid/ask pair each, the buffer is deliberately large enough to avoid loss, and there is no recovery workflow, order execution, feedback into positions, production protocol, live venue data, clock synchronization model, or hardware datapath in this runner. Profits and scores are integer simulation outputs, not executable prices or returns.
