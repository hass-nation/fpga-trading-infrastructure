#!/usr/bin/env python3
"""Audit actual flattened ranker netlists for sink-to-source ready coupling."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
LEGACY="fpga/rtl/opportunity_rank_core.sv"
REGISTERED="fpga/rtl/registered_rank_core.sv"
FIFO="fpga/rtl/registered_ready_fifo.sv"
SCORE="fpga/rtl/pipelined_saturating_score.sv"
TOPK="fpga/rtl/top_k_parallel.sv"
SOURCES=[LEGACY,REGISTERED,FIFO,SCORE,TOPK]

def cone(module,signal):
    drivers={}
    for name,c in module["cells"].items():
        typ=c["type"].lower()
        # No combinational data or enable propagates through a stored state.
        sequential=typ.startswith(("$dff","$adff","$sdff","$aldff","$dlatch","$adlatch"))
        inputs=[bit for port,d in c.get("port_directions",{}).items() if d=="input" for bit in c["connections"][port]]
        for port,d in c.get("port_directions",{}).items():
            if d=="output":
                for bit in c["connections"][port]:
                    if isinstance(bit,int):
                        if bit in drivers:raise ValueError("multiple drivers")
                        drivers[bit]=(name,[] if sequential else inputs)
    stack=list(module["ports"][signal]["bits"]);seen=set()
    while stack:
        bit=stack.pop()
        if not isinstance(bit,int) or bit in seen:continue
        seen.add(bit)
        if bit in drivers:stack.extend(drivers[bit][1])
    return seen

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--output",required=True,type=Path);a=p.parse_args()
    cases=[]
    for split in (0,1):
        for registered in (False,True):
            sources=[SCORE,TOPK,*([FIFO,REGISTERED] if registered else [LEGACY])]
            with tempfile.TemporaryDirectory(prefix="rank-ready-") as tmp:
                path=Path(tmp)/"flat.json"
                subprocess.run(["yosys","-q","-p",f'read_verilog -sv -DFPGA_PARALLEL_TOPK {" ".join(sources)}; chparam -set SPLIT_PRODUCTS {split} opportunity_rank_core; prep -top opportunity_rank_core -flatten; opt; check -assert; write_json "{path}"'],cwd=ROOT,check=True)
                module=json.loads(path.read_text())["modules"]["opportunity_rank_core"]
                sink=set(module["ports"]["rank_enable"]["bits"])
                dependencies={s:bool(cone(module,s)&sink) for s in ("frame_ready","descriptor_ready")}
                if dependencies!={s:not registered for s in dependencies}:
                    raise RuntimeError(f"unexpected ready path split={split} registered={registered}: {dependencies}")
                cases.append({"split_products":bool(split),"registered_ready":registered,"rank_enable_dependency":dependencies,
                              "compiled_sources":sources})
                print(f"PASS rank-ready cone split={split} registered={int(registered)} rank_enable_dependency={int(not registered)}",flush=True)
    a.output.write_text(json.dumps({"schema":"rank-ready-cone-v1","cases":cases,
        "tool":subprocess.check_output(["yosys","-V"],text=True).strip(),
        "source_sha256":{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in SOURCES},
        "limits":["Conservative bit-net dependency overapproximation through flattened comb cells; sequential cells terminate cones. No physical timing claim."]},indent=2)+"\n")
if __name__=="__main__":main()
