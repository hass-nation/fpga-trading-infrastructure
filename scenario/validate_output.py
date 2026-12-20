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
    require(report["schema_version"] == 2, "unsupported schema")
    require(report["scenario"] == "deterministic_cross_venue_execution", "unexpected scenario")
    require(report["fabric"] == {"offered": 12, "delivered": 12, "dropped": 0}, "fabric mismatch")
    require(report["market_data"] == {"decoded": 6, "rejected": 0}, "market-data mismatch")
    require(len(report["books"]) == 3 and all(book["valid"] for book in report["books"]), "invalid books")
    require(all(book["arrival_time_ns"] > book["source_time_ns"] for book in report["books"]), "non-positive delivery latency")
    require(len(report["opportunities"]) == 3, "opportunity mismatch")
    require(report["opportunities"][0]["buy_venue"] == 3, "unexpected best buy venue")
    require(report["opportunities"][0]["sell_venue"] == 2, "unexpected best sell venue")
    execution = report["execution"]
    require(len(execution["acknowledgements"]) == 2, "acknowledgement mismatch")
    require(all(ack["accepted"] for ack in execution["acknowledgements"]), "rejected execution leg")
    require(len(execution["fills"]) == 2, "fill mismatch")
    require({fill["side"] for fill in execution["fills"]} == {"buy", "sell"}, "missing execution side")
    require(sum(fill["quantity"] for fill in execution["fills"] if fill["side"] == "buy") == 10, "buy fill mismatch")
    require(sum(fill["quantity"] for fill in execution["fills"] if fill["side"] == "sell") == 10, "sell fill mismatch")
    require(execution["initial_position"] == execution["final_position"] == 4, "position did not reconcile")
    require(execution["fills"][0]["resulting_position"] != execution["initial_position"], "no interim exposure")
    require(report["simulation_end_ns"] == max(fill["received_ns"] for fill in execution["fills"]), "end time mismatch")
    print(json.dumps({"valid": True, "fills": len(execution["fills"]),
                      "opportunities": len(report["opportunities"])}, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        print(f"validation failed: {error}", file=sys.stderr)
        sys.exit(1)
