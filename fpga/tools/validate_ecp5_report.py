#!/usr/bin/env python3
import json
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


report = json.load(open(sys.argv[1], encoding="utf-8"))
require(report["schema"] == "ecp5-place-route-v1", "bad schema")
require(report["target"] == {"family": "ECP5", "device": "LFE5U-85F", "package": "CABGA381", "speed_grade": "6"}, "bad target")
require(report["design"]["score_width"] == 32, "bad scorer width")
implementation = report["implementation"]
require(implementation["constraint_mhz"] == 5, "bad clock constraint")
require(implementation["timing_met"] and implementation["achieved_mhz"] >= 5, "timing constraint not met")
for name in ("logic_cells", "flip_flops", "multipliers_18x18", "block_ram_18k", "io_cells"):
    resource = report["resources"][name]
    require(0 <= resource["used"] <= resource["available"], f"invalid {name} utilization")
require(report["resources"]["logic_cells"]["used"] > 0, "scorer optimized away")
require(report["resources"]["multipliers_18x18"]["used"] > 0, "DSP arithmetic not mapped")
require(len(implementation["text_config_sha256"]) == 64, "bad configuration hash")
print("ECP5 place-and-route report validated")
