#!/usr/bin/env python3
"""Require two comparable isolated selector improvements and report area."""
import argparse
import json
import math
from pathlib import Path
from compare_score_routes import critical_path, RESOURCES

def load(root,mode,seed):
    directory=root/f"topk-route-{mode}-seed-{seed}"
    r=json.loads((directory/"topk_timing.json").read_text());raw=json.loads((directory/"topk_raw.json").read_text())
    if r["schema"]!="ecp5-topk-route-v1" or r["variant"]!=mode or r["seed"]!=seed or r["constraint_mhz"]!=30 or not r["timing_met"]:
        raise ValueError("mismatched selector route artifact")
    t=raw["fmax"][r["clock"]]
    if len(raw["fmax"])!=1 or r["achieved_mhz"]!=t["achieved"] or t["constraint"]!=30 or t["achieved"]<30:
        raise ValueError("mismatched raw timing")
    if r["resources"]!={k:raw["utilization"][k]["used"] for k in RESOURCES} or r["critical_path"]!=critical_path(raw,r["clock"]):
        raise ValueError("mismatched raw utilization/critical path")
    return r

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--artifacts",required=True,type=Path);p.add_argument("--output",required=True,type=Path);a=p.parse_args()
    pairs=[];identity=None
    for seed in (1,2):
        pair={"seed":seed}
        for mode in ("reference","parallel"):
            r=load(a.artifacts,mode,seed)
            sig={k:r[k] for k in ("target","top","parameters","tools","source_sha256")}
            if identity is None:identity=sig
            if sig!=identity:raise ValueError("unmatched experiment")
            pair[mode]={k:r[k] for k in ("achieved_mhz","resources","critical_path")}
        before,after=pair["reference"],pair["parallel"]
        pair["fmax_ratio"]=after["achieved_mhz"]/before["achieved_mhz"]
        pair["resource_delta"]={k:after["resources"][k]-before["resources"][k] for k in RESOURCES}
        pairs.append(pair)
    ratios=[r["fmax_ratio"] for r in pairs];g=math.sqrt(math.prod(ratios))
    result={"schema":"parallel-topk-route-ab-v1","identity":identity,"pairs":pairs,"geomean_fmax_ratio":g,
            "goal_met":all(x>1 for x in ratios) and g>=1.10,
            "limits":["Matched two seeds and source, scan harness; not board timing. Integrated CDC routes are characterized separately."]}
    a.output.write_text(json.dumps(result,indent=2)+"\n");print(json.dumps(result,indent=2))
    if not result["goal_met"]:raise RuntimeError("isolated top-K optimization missed two-seed >0% / >=10% geomean Fmax gate")
if __name__=="__main__":main()
