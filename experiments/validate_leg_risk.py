#!/usr/bin/env python3
import json
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def main():
    require(len(sys.argv) == 2, "usage: validate_leg_risk.py REPORT")
    with open(sys.argv[1], encoding="utf-8") as stream:
        report = json.load(stream)
    require(report["schema"] == "leg-risk-v1", "bad schema")
    require([case["name"] for case in report["cases"]] ==
            ["partial_cancel", "partial_hedge", "rejected_cancel", "rejected_hedge"], "bad cases")
    partial_cancel, partial_hedge, rejected_cancel, rejected_hedge = report["cases"]
    require(all(case["fabric"]["dropped"] == 0 for case in report["cases"]), "unexpected network loss")
    require(partial_cancel["residual_quantity"] == partial_hedge["residual_quantity"] == 6,
            "partial residual mismatch")
    require(rejected_cancel["residual_quantity"] == rejected_hedge["residual_quantity"] == 10,
            "rejected residual mismatch")
    require(partial_cancel["final_position"] == 10 and rejected_cancel["final_position"] == 14,
            "cancel-only policy unexpectedly neutralized risk")
    require(partial_hedge["final_position"] == rejected_hedge["final_position"] == 4,
            "hedge policy did not neutralize risk")
    require(partial_hedge["hedge_slippage"] == 30 and rejected_hedge["hedge_slippage"] == 50,
            "hedge slippage mismatch")
    require(partial_hedge["cash_flow"] == 10 - partial_hedge["hedge_slippage"],
            "partial hedge cash flow mismatch")
    require(rejected_hedge["cash_flow"] == 10 - rejected_hedge["hedge_slippage"],
            "rejected hedge cash flow mismatch")
    require(all(case["exposure_duration_ns"] > 0 for case in report["cases"]), "missing exposure duration")
    print(json.dumps({"cases": 4, "valid": True}, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        print(f"validation failed: {error}", file=sys.stderr)
        sys.exit(1)
