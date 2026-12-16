# FPGA Trading Infrastructure
Independent research prototype; not affiliated with Optiver.

## Exchange replay
Build with CMake and a C++20 compiler:
```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
printf 'ADD A 1 S 100 10\nADD A 2 B 101 5\n' | build/exchange_replay
```
Output columns: input line, maker ID, taker ID, execution price, quantity.

Commands: ADD symbol id B|S price qty; AMEND symbol id price qty; CANCEL symbol id.
IDs must increase per instrument for new orders. Prices and quantities are positive integer ticks/lots. Same-price size reductions preserve priority; increases and price changes lose priority. Executions occur at resting prices. The simulator is single-threaded and stops on malformed input.

The order book uses ordered price levels, linked FIFO queues and a live-ID hash index. Cancellation is expected constant-time lookup plus logarithmic level lookup. No historical ID set is retained. This is a correctness-oriented baseline, not an allocation-free low-latency implementation.

## Next milestones
Binary market data, discrete-event network simulation, CPU scoring, RTL accelerator, differential verification, reproducible benchmarks. No physical FPGA performance claims.
