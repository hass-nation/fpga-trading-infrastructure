#!/usr/bin/env python3
import json
import sys


def require(value, message):
    if not value:
        raise ValueError(message)


def main():
    require(len(sys.argv) == 2, "usage: validate_stage_latency.py REPORT")
    source = sys.stdin if sys.argv[1] == "-" else open(sys.argv[1], encoding="utf-8")
    try:
        report = json.load(source)
    finally:
        if source is not sys.stdin:
            source.close()
    require(report["schema"] == "stage-latency-v1", "bad schema")
    require(report["clock_domain"] == "simulated_time_only", "mixed clock domain")
    require(report["instantaneous_model_stages"] == ["decode", "book_update", "ranking"], "bad zero-time stages")
    require(len(report["stages"]) == 6 and len(report["book_ready_ns"]) == 3, "bad stage coverage")
    for stage in report["stages"]:
        require(stage["unit"] == "simulated_ns" and len(stage["samples"]) == 6, "bad samples")
        require(stage["p50"] <= stage["p99"] <= stage["max"], "bad percentiles")
    require(report["decision_ns"] == max(book["time"] for book in report["book_ready_ns"]), "bad decision boundary")
    print(json.dumps({"valid": True, "stages": 6}, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        print(f"validation failed: {error}", file=sys.stderr)
        sys.exit(1)
