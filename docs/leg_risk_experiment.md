# Partial-fill leg-risk experiment

The experiment sends a ten-unit buy to venue 3 and a ten-unit sell to venue 2 through the production fabric model. Venue 2 either exposes four units of liquidity or rejects the order. A cancel-only policy stops after the incomplete IOC leg; a hedge policy derives the exact residual from fill-driven position and sends an offsetting IOC to venue 1 at a worse price.

| Schedule and policy | Residual after legs | Final position | Exposure duration (ns) | Hedge slippage | Hedged cash flow |
| --- | ---: | ---: | ---: | ---: | ---: |
| Partial, cancel only | 6 | 10 | 534 | 0 | not realized |
| Partial, hedge | 6 | 4 | 2,686 | 30 | -20 |
| Rejected, cancel only | 10 | 14 | 22 | 0 | not realized |
| Rejected, hedge | 10 | 4 | 2,174 | 50 | -40 |

The intended cross has ten units of gross value. Hedging six units five price units worse costs 30, while hedging ten costs 50, so the completed cash flows are `10 - slippage`. Cancel-only cash flow is deliberately not labeled profit because it retains directional inventory whose value is not marked in this model.

Exposure duration begins with the first position-changing fill and ends at the final scheduled event. For cancel-only cases this is only the observation boundary, not a claim that risk disappears. The hedge cases include detection after both original-leg feedback streams and another network/exchange round trip.

This four-case deterministic experiment has fixed prices, liquidity, and processing delays. It does not model dynamic hedge prices, queue position, market impact, concurrent participants, cancel acknowledgements for already-cancelled IOC residuals, retry after hedge rejection, or a valuation horizon for open inventory.
