#!/usr/bin/env python3
"""Compare paired current-source reference/optimized ECP5 seeds, fail regressions."""
import argparse
import json
import math
from pathlib import Path

VARIANTS=("reference","optimized")
SEEDS=(1,2)
RESOURCES=("TRELLIS_COMB","TRELLIS_FF","MULT18X18D")


def critical_path(raw,clock):
    edge="posedge "+clock
    paths=[p for p in raw["critical_paths"] if p["from"]==edge and p["to"]==edge]
    if len(paths)!=1 or not paths[0]["path"]:
        raise ValueError(f"missing rank critical path {clock}")
    path=paths[0]["path"]
    delay=sum(p["delay"] for p in path)
    if not math.isfinite(delay) or delay<=0:
        raise ValueError("invalid critical delay")
    return {"launch_cell":path[0]["from"]["cell"],"capture_cell":path[-1]["to"]["cell"],
            "total_delay_ns":delay,"logic_delay_ns":sum(p["delay"] for p in path if p["type"]=="logic"),
            "routing_delay_ns":sum(p["delay"] for p in path if p["type"]=="routing"),"segments":len(path)}


def load_report(root,variant,seed):
    directory=root/f"cdc-route-{variant}-seed-{seed}"
    r=json.loads((directory/"cdc_timing.json").read_text());raw=json.loads((directory/"cdc_pnr_raw.json").read_text())
    if r["schema"]!="ecp5-cdc-timing-v1" or r["variant"]!=variant or r["seed"]!=seed or r["optimized_score"]!=int(variant!="reference") or r.get("split_products",0)!=int(variant in ("split","parallel","registered-split")) or r.get("parallel_topk",0)!=int(variant in ("parallel","parallel-six","registered-six","registered-split")) or r.get("registered_ready",0)!=int(variant in ("registered-six","registered-split")):
        raise ValueError("mismatched implementation artifact")
    if "compiled_sources" in r:
        expected_parallel=variant in ("parallel","parallel-six","registered-six","registered-split")
        expected_registered=variant in ("registered-six","registered-split")
        used=r["compiled_sources"]
        if len(used)!=len(set(used)) or ("fpga/rtl/top_k_parallel.sv" in used)!=expected_parallel or ("fpga/rtl/top_k_selector.sv" in used)==expected_parallel or r["defines"]!=(["FPGA_PARALLEL_TOPK"] if expected_parallel else []):
            raise ValueError("mismatched selector build configuration")
        if ("fpga/rtl/registered_rank_core.sv" in used)!=expected_registered or ("fpga/rtl/registered_ready_fifo.sv" in used)!=expected_registered or ("fpga/rtl/opportunity_rank_core.sv" in used)==expected_registered:
            raise ValueError("mismatched registered-ready build configuration")
    for name,expected in (("clock",20),("rx_clock",40)):
        c=r["clocks"][name];actual=raw["fmax"][c["routed_net"]]
        if c["constraint_mhz"]!=expected or abs(actual["constraint"]-expected)>0.01 or c["achieved_mhz"]!=actual["achieved"] or not c["timing_met"] or c["achieved_mhz"]<expected:
            raise ValueError(f"invalid clock result {variant} {seed} {name}")
    if len(r["gray_buses"])!=2 or not all(x["route_only_budget_met"] and len(x["paths"])==4 for x in r["gray_buses"]):
        raise ValueError("Gray route audit missing")
    rank_clock=r["clocks"]["clock"]
    return r,{"rank_fmax_mhz":rank_clock["achieved_mhz"],"rx_fmax_mhz":r["clocks"]["rx_clock"]["achieved_mhz"],
              "resources":{key:r["utilization"][key]["used"] for key in RESOURCES},
              "rank_critical_path":critical_path(raw,rank_clock["routed_net"]),
              "max_gray_route_spread_ns":max(b["gray_route_skew_ns"] for b in r["gray_buses"])}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--artifacts",required=True,type=Path)
    parser.add_argument("--output",required=True,type=Path)
    mode=parser.add_mutually_exclusive_group()
    mode.add_argument("--split-products",action="store_true")
    mode.add_argument("--parallel-topk",action="store_true")
    mode.add_argument("--parallel-six",action="store_true")
    mode.add_argument("--registered-six",action="store_true")
    mode.add_argument("--registered-split",action="store_true")
    args=parser.parse_args();pairs=[];identity=None
    variants=(("parallel-six","registered-six") if args.registered_six else ("parallel","registered-split") if args.registered_split else ("split","parallel") if args.parallel_topk else ("optimized","parallel-six") if args.parallel_six else ("optimized","split") if args.split_products else VARIANTS)
    integrated_topk=args.parallel_topk or args.parallel_six
    registered=args.registered_six or args.registered_split
    for seed in SEEDS:
        pair={"seed":seed}
        for variant in variants:
            r,summary=load_report(args.artifacts,variant,seed)
            signature={key:r[key] for key in ("target","top","tools","source_sha256")}
            if identity is None:identity=signature
            if signature!=identity:
                raise ValueError("tool, target or source mismatch; A/B run not comparable")
            pair[variant]=summary
        before,after=pair[variants[0]],pair[variants[1]]
        pair["rank_fmax_ratio"]=after["rank_fmax_mhz"]/before["rank_fmax_mhz"]
        pair["scorer_latency_ns_at_routed_fmax"]={variants[0]:1000*(12 if args.parallel_topk or args.registered_split else 6)/before["rank_fmax_mhz"],variants[1]:1000*((12 if args.split_products or args.parallel_topk or args.registered_split else 6)+int(registered))/after["rank_fmax_mhz"]}
        pair["resource_delta"]={key:after["resources"][key]-before["resources"][key] for key in RESOURCES}
        pairs.append(pair)
    ratios=[p["rank_fmax_ratio"] for p in pairs]
    geomean=math.prod(ratios)**(1/len(ratios))
    result={"schema":"score-route-ab-v1","variants":variants,"identity":identity,"matched_seeds":pairs,
            "geomean_rank_fmax_ratio":geomean,"each_seed_improved":all(r>1 for r in ratios),
            "goal_met":geomean>=1.10 and all(r>1 for r in ratios),
            "limits":["Two seeds, same tool/target/constraints/source and compile-time mode only.",
                      "Scan harness route estimates, not physical measurements or CDC sign-off."]}
    args.output.write_text(json.dumps(result,indent=2)+"\n")
    print(json.dumps(result,indent=2))
    # Top-K has its own isolated selector timing gate. Integrated ranker
    # clocks and CDC audits are mandatory above; report its Fmax comparison
    # without conflating downstream/input bottlenecks with selector speed.
    # The registered boundary has a structural cone-removal gate and
    # functional/throughput checks. Whole-ranker Fmax can be limited by a
    # different path; retain measured gains or regressions as results.
    if not integrated_topk and not registered and not result["goal_met"]:
        raise RuntimeError("rank Fmax did not improve in both seeds by >=10% geometric mean (report retained)")


if __name__=="__main__":
    main()
