#!/usr/bin/env python3
import json
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


report = json.load(sys.stdin if sys.argv[1] == "-" else open(sys.argv[1], encoding="utf-8"))
require(report["schema"] == "fixed-point-sensitivity-v1", "bad schema")
require(report["batches"] >= 100 and report["candidates_per_batch"] >= 16, "experiment too small")
require(report["oracle"] == "signed_128_bit_no_saturation", "bad oracle")
configs = report["configurations"]
require([item["width"] for item in configs] == [16, 32, 64], "unexpected widths")
for item in configs:
    for field in ("top1_agreement", "mean_top5_overlap", "pairwise_concordance", "saturation_rate"):
        require(0 <= item[field] <= 1, f"invalid {field}")
require(configs[0]["saturation_rate"] > 0, "16-bit workload does not exercise saturation")
require(configs[2]["saturation_rate"] == 0, "64-bit workload unexpectedly saturates")
require(configs[2]["top1_agreement"] == 1 and configs[2]["pairwise_concordance"] == 1,
        "64-bit result differs from oracle")
require(configs[0]["pairwise_concordance"] <= configs[1]["pairwise_concordance"] <= configs[2]["pairwise_concordance"],
        "ordering agreement is not monotonic")
print("fixed-point sensitivity report validated")
