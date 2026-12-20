#!/usr/bin/env python3
import json
import sys


def require(value, message):
    if not value:
        raise ValueError(message)


def main():
    require(len(sys.argv) == 2, "usage: validate_congestion.py REPORT")
    if sys.argv[1] == "-":
        report = json.load(sys.stdin)
    else:
        with open(sys.argv[1], encoding="utf-8") as stream:
            report = json.load(stream)
    require(report["schema"] == "congestion-opportunity-v1", "bad schema")
    require([case["name"] for case in report["cases"]] == ["baseline", "queued", "overload"], "bad cases")
    baseline, queued, overload = report["cases"]
    require(baseline["fabric"]["dropped"] == queued["fabric"]["dropped"] == 0, "loss in lossless cases")
    require(queued["quote_latency_ns"]["p99"] > baseline["quote_latency_ns"]["p99"], "tail delay did not increase")
    require(queued["opportunities"] < baseline["opportunities"], "queued delay did not reduce opportunities")
    require(overload["fabric"]["dropped"] > 0, "overload did not drop")
    require(overload["valid_books"] < baseline["valid_books"], "overload did not invalidate books")
    require(overload["opportunities"] < baseline["opportunities"], "overload did not reduce opportunities")
    print(json.dumps({"valid": True, "cases": 3}, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        print(f"validation failed: {error}", file=sys.stderr)
        sys.exit(1)
