#!/usr/bin/env python3
import json
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def main():
    require(len(sys.argv) == 2, "usage: validate_execution_recovery.py REPORT")
    with open(sys.argv[1], encoding="utf-8") as stream:
        report = json.load(stream)
    require(report["schema"] == "execution-recovery-v1" and report["max_attempts"] == 3, "bad schema")
    require([case["name"] for case in report["cases"]] ==
            ["lost_then_recovered", "duplicate_feedback", "rejected_then_fallback", "loss_exhausted"],
            "bad cases")
    recovered, duplicated, fallback, exhausted = report["cases"]
    require(all(case["fabric"]["dropped"] == 0 for case in report["cases"]), "unexpected fabric loss")
    require(recovered["requests"] == 2 and recovered["venue_executions"] == 1 and recovered["recovered"],
            "lost feedback was not recovered idempotently")
    require(duplicated["duplicate_feedback"] == 2 and duplicated["accepted_feedback"] == 2 and
            duplicated["recovered"], "duplicates were not suppressed")
    require(fallback["rejected_orders"] == 1 and fallback["venue_executions"] == 1 and fallback["recovered"],
            "rejected hedge fallback failed")
    require(exhausted["requests"] == report["max_attempts"] and exhausted["exhausted"],
            "retry bound was not enforced")
    require(exhausted["venue_executions"] == 1, "retry executed hedge more than once")
    require(exhausted["observed_position"] == 14 and exhausted["actual_position"] == 4,
            "exhaustion did not preserve position uncertainty")
    print(json.dumps({"cases": 4, "valid": True}, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        print(f"validation failed: {error}", file=sys.stderr)
        sys.exit(1)
