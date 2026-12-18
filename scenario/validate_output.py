#!/usr/bin/env python3
import json
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def main():
    require(len(sys.argv) == 2, "usage: validate_output.py REPORT")
    with open(sys.argv[1], encoding="utf-8") as stream:
        report = json.load(stream)
    require(report["schema_version"] == 1, "unsupported schema")
    require(report["scenario"] == "deterministic_cross_venue", "unexpected scenario")
    require(report["fabric"] == {"offered": 6, "delivered": 6, "dropped": 0}, "fabric mismatch")
    require(report["market_data"] == {"decoded": 6, "rejected": 0}, "market-data mismatch")
    require(len(report["books"]) == 3 and all(book["valid"] for book in report["books"]), "invalid books")
    require(all(book["arrival_time_ns"] > book["source_time_ns"] for book in report["books"]), "non-positive delivery latency")
    require(len(report["opportunities"]) == 3, "opportunity mismatch")
    require(report["opportunities"][0]["buy_venue"] == 3, "unexpected best buy venue")
    require(report["opportunities"][0]["sell_venue"] == 2, "unexpected best sell venue")
    print(json.dumps({"valid": True, "opportunities": len(report["opportunities"])}, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        print(f"validation failed: {error}", file=sys.stderr)
        sys.exit(1)
