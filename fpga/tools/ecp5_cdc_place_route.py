#!/usr/bin/env python3
"""Two-clock ECP5 timing experiment plus exact Gray synchronizer route audit."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import subprocess
import tempfile

from synthesize_cdc_ranker import SOURCES

ROOT = Path(__file__).resolve().parents[2]
TOP = "ecp5_cdc_ranker_target"
TARGET = "fpga/target/ecp5_cdc_ranker_target.sv"
CLOCKS = {"rx_clock":40, "clock":20}


def gray_paths(module):
    """Use actual mapped bit connectivity, not substring guesses for cells."""
    cells,nets,ports=module["cells"],module["netnames"],module["ports"]
    clock_bits={name:ports[name]["bits"][0] for name in CLOCKS}
    if len(set(clock_bits.values()))!=2:
        raise ValueError("clock nets merged")
    drivers={}
    sinks={}
    for name,cell in cells.items():
        for port,bits in cell["connections"].items():
            direction=cell["port_directions"][port]
            for bit in bits:
                if isinstance(bit,int):
                    (drivers if direction=="output" else sinks).setdefault(bit,[]).append((name,port))
    def bits(name):
        result=nets["dut.crossing."+name]["bits"]
        if len(result)!=4 or len(set(result))!=4 or not all(isinstance(b,int) for b in result):
            raise ValueError(f"missing or collapsed Gray vector {name}")
        return result
    def ff(bit,clock):
        endpoints=drivers.get(bit,[])
        if len(endpoints)!=1:
            raise ValueError(f"invalid register driver {endpoints}")
        name,port=endpoints[0];cell=cells[name]
        if cell["type"]!="TRELLIS_FF" or port!="Q" or cell["connections"]["CLK"]!=[clock_bits[clock]]:
            raise ValueError(f"not an FF in expected domain: {name} {clock}")
        return name,cell
    result=[]
    for raw,stage1,stage2,source_clk,dest_clk in (("wgray","wgray_r1","wgray_r2","rx_clock","clock"),
                                                ("rgray","rgray_w1","rgray_w2","clock","rx_clock")):
        paths=[]
        for idx,(raw_bit,s1,s2) in enumerate(zip(bits(raw),bits(stage1),bits(stage2))):
            src,_=ff(raw_bit,source_clk);first,c1=ff(s1,dest_clk);second,c2=ff(s2,dest_clk)
            if len({src,first,second})!=3 or c1["connections"].get("DI")!=[raw_bit] or c2["connections"].get("DI")!=[s1]:
                raise ValueError(f"not a direct two-register chain {raw}[{idx}]")
            if sinks[s1]!=[(second,"DI")]:
                raise ValueError(f"first-stage fanout is not isolated {raw}[{idx}]: {sinks[s1]}")
            paths.append({"bit":idx,"source":src,"stage1":first,"stage2":second})
        result.append({"bus":raw,"source_clock":source_clk,"destination_clock":dest_clk,"paths":paths})
    return result


def sdf_interconnects(sdf):
    """nextpnr emits flat top-cell INTERCONNECT entries in SDF; timescale explicit."""
    unit=re.search(r"\(TIMESCALE\s+(\d+)\s*(ps|ns|us)\s*\)",sdf)
    if not unit:
        raise ValueError("SDF timescale missing or unsupported")
    scale=int(unit[1])*{"ps":0.001,"ns":1.0,"us":1000.0}[unit[2]]
    links={}
    for match in re.finditer(r"\(INTERCONNECT\s+(\S+)\s+(\S+)\s+((?:\([^()]+\)\s*)+)\)",sdf):
        source,dest,delay=match.groups()
        # SDF escapes punctuation in flattened cell names. Port separator is '/'.
        source=source.replace("\\","");dest=dest.replace("\\","")
        numbers=[float(v) for v in re.findall(r"-?\d+(?:\.\d+)?",delay)]
        if numbers:
            key=(source,dest)
            if key in links:
                raise ValueError(f"duplicate SDF interconnect {key}")
            links[key]=max(numbers)*scale  # largest rise/fall/min/typ/max entry
    if not links:
        raise ValueError("no SDF interconnect data")
    return links


def measure_paths(paths,links):
    def delay_between(source,dest):
        # Packing may rename the destination data port from DI to M; match
        # the registered cell endpoints identified via mapped connectivity.
        candidates=[(a,b,d) for (a,b),d in links.items()
                    if a.rsplit("/",1)[0]==source and b.rsplit("/",1)[0]==dest]
        if len(candidates)!=1 or not math.isfinite(candidates[0][2]) or candidates[0][2]<0:
            raise ValueError(f"expected one SDF route from {source} to {dest}, found {candidates}")
        a,b,d=candidates[0]
        return {"source_pin":a,"destination_pin":b,"delay_ns":d}
    for bus in paths:
        for row in bus["paths"]:
            row["source_to_stage1"]=delay_between(row["source"],row["stage1"])
            row["stage1_to_stage2"]=delay_between(row["stage1"],row["stage2"])
        delays=[p["source_to_stage1"]["delay_ns"] for p in bus["paths"]]
        stage_delays=[p["stage1_to_stage2"]["delay_ns"] for p in bus["paths"]]
        src_period=1000/CLOCKS[bus["source_clock"]]
        dst_period=1000/CLOCKS[bus["destination_clock"]]
        bus.update({"source_period_ns":src_period,"destination_period_ns":dst_period,
                    "max_source_to_stage1_ns":max(delays),"gray_route_skew_ns":max(delays)-min(delays),
                    "max_stage1_to_stage2_ns":max(stage_delays),
                    "route_only_budget_met":max(delays)<src_period and max(delays)-min(delays)<src_period and max(stage_delays)<dst_period})
    return paths


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seed",type=int,required=True,choices=(1,2))
    parser.add_argument("--variant",choices=("reference","optimized","split","parallel","parallel-six","registered-six","registered-split"),default="optimized")
    parser.add_argument("--output",type=Path,required=True)
    parser.add_argument("--raw-report",type=Path,required=True)
    args=parser.parse_args()
    sources=[*SOURCES,TARGET]
    all_sources=[*sources,"fpga/rtl/top_k_parallel.sv","fpga/rtl/registered_rank_core.sv","fpga/rtl/registered_ready_fifo.sv"]
    optimized=int(args.variant!="reference")
    split=int(args.variant in ("split","parallel","registered-split"))
    parallel=int(args.variant in ("parallel","parallel-six","registered-six","registered-split"))
    registered=int(args.variant in ("registered-six","registered-split"))
    # Legacy modes compile exactly the pre-milestone source list and options.
    # The alternative implements the same selector module ABI.
    if parallel:sources=["fpga/rtl/top_k_parallel.sv" if p=="fpga/rtl/top_k_selector.sv" else p for p in sources]
    if registered:sources=[q for p in sources for q in (["fpga/rtl/registered_ready_fifo.sv","fpga/rtl/registered_rank_core.sv"] if p=="fpga/rtl/opportunity_rank_core.sv" else [p])]
    defines="-DFPGA_PARALLEL_TOPK " if parallel else ""
    with tempfile.TemporaryDirectory(prefix="cdc-pnr-") as tmp:
        netlist,config,report,sdf,constraints=(Path(tmp)/x for x in ("mapped.json","design.config","report.json","design.sdf","clocks.py"))
        constraints.write_text("".join(f'ctx.addClock("{clock}", {mhz})\n' for clock,mhz in CLOCKS.items()))
        subprocess.run(["yosys","-q","-p",f'read_verilog -sv {defines}{" ".join(sources)}; chparam -set OPTIMIZED_SCORE {optimized} -set SPLIT_PRODUCTS {split} {TOP}; synth_ecp5 -top {TOP} -json "{netlist}"; check -assert'],cwd=ROOT,check=True)
        paths=gray_paths(json.loads(netlist.read_text())["modules"][TOP])
        print("Verified eight mapped two-stage pointer synchronizer chains",flush=True)
        subprocess.run(["nextpnr-ecp5","--85k","--package","CABGA381","--speed","6","--seed",str(args.seed),
                        "--pre-pack",str(constraints),"--timing-allow-fail","--lpf-allow-unconstrained",
                        "--json",str(netlist),"--textcfg",str(config),"--report",str(report),"--sdf",str(sdf)],cwd=ROOT,check=True)
        raw=json.loads(report.read_text());args.raw_report.write_bytes(report.read_bytes())
        clocks=raw["fmax"]
        if len(clocks)!=2:
            raise ValueError(f"expected two routed clocks, got {clocks}")
        results={}
        for name,target in CLOCKS.items():
            matched=[(net,t) for net,t in clocks.items() if abs(t["constraint"]-target)<0.01]
            if len(matched)!=1 or matched[0][1]["achieved"]<=0:
                raise ValueError(f"missing distinct clock constraint {name} {target}: {clocks}")
            net,t=matched[0]
            if ("rx_clock" in net)!=(name=="rx_clock"):
                raise ValueError(f"clock name/frequency mismatch {name}: {net}")
            results[name]={"routed_net":net,"constraint_mhz":target,"achieved_mhz":t["achieved"],"timing_met":t["achieved"]>=target}
        links=sdf_interconnects(sdf.read_text())
        paths=measure_paths(paths,links)
        version=subprocess.run(["nextpnr-ecp5","--version"],check=True,capture_output=True,text=True)
        result={"schema":"ecp5-cdc-timing-v1","target":{"device":"LFE5U-85F","package":"CABGA381","speed":6},"top":TOP,"seed":args.seed,"variant":args.variant,"optimized_score":optimized,"split_products":split,"parallel_topk":parallel,"registered_ready":registered,
                "tools":{"yosys":subprocess.check_output(["yosys","-V"],text=True).strip(),"nextpnr":(version.stdout or version.stderr).strip()},
                "clocks":results,"gray_buses":paths,"utilization":raw["utilization"],
                "source_sha256":{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in all_sources},"compiled_sources":sources,"defines":["FPGA_PARALLEL_TOPK"] if parallel else [],
                "sdf_sha256":hashlib.sha256(sdf.read_bytes()).hexdigest(),"text_config_sha256":hashlib.sha256(config.read_bytes()).hexdigest(),
                "limits":["Timing-only scan harness; unconstrained external pins; no deployed bitstream.",
                          "Gray checks use routed SDF interconnect only, not clock-to-Q, setup/hold, clock skew or MTBF.",
                          "Post-route delay/skew review, not enforced CDC path constraints or physical sign-off."]}
        args.output.write_text(json.dumps(result,indent=2)+"\n")
        print(json.dumps({"clocks":results,"gray_buses":[{k:v for k,v in bus.items() if k!="paths"} for bus in paths]},indent=2))
        if not all(t["timing_met"] for t in results.values()) or not all(bus["route_only_budget_met"] for bus in paths):
            raise RuntimeError("clock/route-only target missed (report retained)")


if __name__=="__main__":
    main()
