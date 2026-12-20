#!/usr/bin/env python3
import json,sys
def require(condition,message):
 if not condition:raise ValueError(message)
report=json.load(open(sys.argv[1],encoding="utf-8"));require(report["schema"]=="ecp5-architecture-comparison-v2","bad schema")
require(report["target"]=={"family":"ECP5","device":"LFE5U-85F","package":"CABGA381","speed_grade":"6"},"bad target")
configs=report["configurations"];require([item["name"]for item in configs]==["two_register","six_register_arithmetic"],"bad configurations")
for item in configs:
 require(item["score_width"]==32 and item["initiation_interval"]==1,"bad architecture metadata");implementation=item["implementation"]
 require(implementation["timing_met"]and implementation["achieved_mhz"]>=implementation["constraint_mhz"],"timing constraint not met");require(len(implementation["text_config_sha256"])==64,"bad configuration hash")
 for name in("logic_cells","flip_flops","multipliers_18x18","block_ram_18k","io_cells"):
  resource=item["resources"][name];require(0<=resource["used"]<=resource["available"],f"invalid {name} utilization")
 require(item["resources"]["logic_cells"]["used"]>0,"scorer optimized away");require(item["resources"]["multipliers_18x18"]["used"]>0,"DSP arithmetic not mapped")
require(configs[1]["latency_cycles"]>configs[0]["latency_cycles"],"pipelining did not add latency")
require(configs[1]["implementation"]["achieved_mhz"]>2*configs[0]["implementation"]["achieved_mhz"],"insufficient timing improvement")
require(configs[1]["resources"]["flip_flops"]["used"]>configs[0]["resources"]["flip_flops"]["used"],"pipeline registers not visible")
print("ECP5 architecture comparison validated")
