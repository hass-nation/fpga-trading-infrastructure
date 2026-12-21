#!/usr/bin/env python3
import json
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def main():
    require(len(sys.argv) == 2, "usage: validate_execution_session.py REPORT")
    with open(sys.argv[1], encoding="utf-8") as stream:
        report = json.load(stream)
    require(report["schema"] == "execution-session-v1" and report["record_bytes"] == 54, "bad schema")
    require([case["name"] for case in report["cases"]] ==
            ["clean_restart", "tail_recovery", "gap_escalation", "corruption_escalation"], "bad cases")
    clean, tail, gap, corrupt = report["cases"]
    require(clean["health"] == tail["health"] == "healthy", "healthy replay failed")
    require(clean["position"] == tail["position"] == 4 and clean["expected_sequence"] == tail["expected_sequence"] == 3,
            "replayed state mismatch")
    require(gap["health"] == "escalated" and gap["position"] == 14 and gap["expected_sequence"] == 2,
            "gap was not fail-closed")
    require(corrupt["health"] == "escalated" and corrupt["corruption_detected"] and corrupt["position"] == 14,
            "corruption was not fail-closed")
    require(gap["operator_escalated"] and corrupt["operator_escalated"], "operator escalation missing")
    print(json.dumps({"cases": 4, "valid": True}, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, json.JSONDecodeError) as error:
        print(f"validation failed: {error}", file=sys.stderr)
        sys.exit(1)
