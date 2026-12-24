#!/usr/bin/env python3
"""Validate raw deterministic simulated traces and summarize across seeds."""
import collections
import itertools
import json
import sys

DEADLINE = 8000
SPINES = (1, 2, 4, 8)
BUFFERS = (2048, 65536)
FLOWS = (4, 64)
SEEDS = range(64)


def check(condition, message):
    if not condition:
        raise ValueError(message)


def percentile(values, p):
    if not values:
        return None
    values = sorted(values)
    return values[(len(values) * p + 99) // 100 - 1]


def validate(case):
    spines, buffer, flows, seed = (case[k] for k in ("spines", "buffer_bytes", "flows", "seed"))
    paths = case["paths"]
    check(len(paths) == spines, "path count")
    for path in paths:
        check(all(type(v) is int and v >= 0 for v in path.values()), "negative path counter")
        check(path["background"] <= path["offered"], "background count")
        check(path["offered"] == path["delivered"] + path["up_drops"] + path["down_drops"], "path accounting")
        check(path["background"] % (64 // flows) == 0, "flow split between paths")
    check(sum(p["background"] for p in paths) == 64, "background total")
    check(sum(p["offered"] for p in paths) == 70, "offered total")
    delivered = sum(p["delivered"] for p in paths)
    quotes = case["quotes"]
    ids = set()
    feed = collections.defaultdict(list)
    for ident, source, arrival in quotes:
        check(1 <= ident <= 6 and ident not in ids, "duplicate/invalid quote ID")
        ids.add(ident)
        check(source == ((ident-1)//2)*100 and arrival-source >= 192, "quote timestamps")
        if arrival <= DEADLINE:
            feed[(ident-1)//2].append(ident)
    on_time = sum(map(len, feed.values()))
    valid = sum(v == [2*i+1, 2*i+2] for i, v in feed.items())
    check(len(quotes) <= delivered, "delivery count")
    check(case["on_time_quotes"] == on_time and case["valid_books"] == valid, "deadline reconstruction")
    # All three synthetic venue pairs cross in one direction, so every
    # complete pair of valid books creates exactly one ranked opportunity.
    check(case["opportunities"] == valid*(valid-1)//2, "opportunity count mismatch")
    if buffer == 65536:
        check(delivered == 70 and len(quotes) == 6, "roomy buffer lost traffic")
    return spines, buffer, flows, seed


def summarize(cases):
    groups = collections.defaultdict(list)
    seen = set()
    for case in cases:
        key = validate(case)
        check(key not in seen, "duplicate configuration")
        seen.add(key)
        groups[key[:3]].append(case)
    check(seen == set(itertools.product(SPINES, BUFFERS, FLOWS, SEEDS)), "incomplete factorial")
    results = []
    for (spines, buffer, flows), rows in sorted(groups.items()):
        if spines == 1:
            normalized = [{k: v for k, v in c.items() if k != "seed"} for c in rows]
            check(all(c == normalized[0] for c in normalized), "seed changed single-spine result")
        max_bg = [max(p["background"] for p in c["paths"]) for c in rows]
        latencies = [arrival-source for c in rows for _, source, arrival in c["quotes"]]
        on_time = sum(c["on_time_quotes"] for c in rows)
        dropped = sum(p["up_drops"]+p["down_drops"] for c in rows for p in c["paths"])
        results.append({
            "spines": spines, "buffer_bytes": buffer, "flows": flows, "seeds": len(rows),
            "max_background_packets": {"p50": percentile(max_bg,50), "p95": percentile(max_bg,95), "max": max(max_bg)},
            "fabric_dropped_packets": dropped,
            "delivered_quotes": len(latencies), "on_time_quotes": on_time, "offered_quotes": 384,
            "delivered_quote_latency_ns": {"p50": percentile(latencies,50), "p99": percentile(latencies,99), "max": max(latencies,default=None)},
            "opportunities_at_deadline": sum(c["opportunities"] for c in rows),
            "seeds_with_all_three_opportunities": sum(c["opportunities"]==3 for c in rows),
        })
    return {"schema":"ecmp-seed-sweep-summary-v1","cases":len(cases),"deadline_ns":DEADLINE,
            "bandwidth_bps":10000000000,"background_packets_per_case":64,"background_bytes":512,
            "groups":results}


if __name__ == "__main__":
    try:
        cases = [json.loads(line) for line in sys.stdin if line.strip()]
        print(json.dumps(summarize(cases),indent=2))
    except (ValueError, KeyError, TypeError, IndexError) as exc:
        sys.exit(f"ecmp analysis: {exc}")
