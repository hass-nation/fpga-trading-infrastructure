#!/usr/bin/env python3
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[2]
CONFIGS=[
 ("score_w16","saturating_score_pipeline","fpga/rtl/saturating_score_pipeline.sv",{"WIDTH":16,"ID_WIDTH":16}),
 ("score_w32","saturating_score_pipeline","fpga/rtl/saturating_score_pipeline.sv",{"WIDTH":32,"ID_WIDTH":16}),
 ("score_w64","saturating_score_pipeline","fpga/rtl/saturating_score_pipeline.sv",{"WIDTH":64,"ID_WIDTH":16}),
 ("topk_k2","top_k_selector","fpga/rtl/top_k_selector.sv",{"WIDTH":32,"ID_WIDTH":16,"K":2}),
 ("topk_k4","top_k_selector","fpga/rtl/top_k_selector.sv",{"WIDTH":32,"ID_WIDTH":16,"K":4}),
 ("topk_k8","top_k_selector","fpga/rtl/top_k_selector.sv",{"WIDTH":32,"ID_WIDTH":16,"K":8}),
 ("decoder","binary_message_decoder","fpga/rtl/binary_message_decoder.sv",{}),
]
def source_hash(path):return hashlib.sha256((ROOT/path).read_bytes()).hexdigest()
def run(name,top,source,parameters):
    chparam=("chparam "+" ".join(f"-set {key} {value}" for key,value in parameters.items())+f" {top}; ") if parameters else ""
    commands=f"read_verilog -sv {source}; {chparam}hierarchy -check -top {top}; proc; opt; memory_map; opt; techmap; opt; check; stat -json"
    result=subprocess.run(["yosys","-p",commands],cwd=ROOT,text=True,capture_output=True,check=True)
    start=result.stdout.rfind('\n{')+1
    if start<=0:start=result.stdout.find('{')
    stats,_=json.JSONDecoder().raw_decode(result.stdout[start:])
    module=stats["modules"][f"\\{top}"]
    cells={key.lstrip("\\"):value for key,value in sorted(module.get("num_cells_by_type",{}).items())}
    return {"name":name,"top":top,"source":source,"source_sha256":source_hash(source),"parameters":parameters,
            "statistics":{"wires":module["num_wires"],"wire_bits":module["num_wire_bits"],"public_wires":module["num_pub_wires"],"public_wire_bits":module["num_pub_wire_bits"],"memories":module["num_memories"],"memory_bits":module["num_memory_bits"],"processes":module["num_processes"],"cells":module["num_cells"],"cells_by_type":cells}}
def main():
    parser=argparse.ArgumentParser();parser.add_argument("--output",required=True);args=parser.parse_args()
    version=subprocess.run(["yosys","-V"],text=True,capture_output=True,check=True).stdout.strip()
    report={"schema":"fpga-resource-scaling-v1","tool":version,"flow":"read_verilog; chparam; hierarchy; proc; opt; memory_map; techmap; opt; check; stat -json","device":None,"configurations":[run(*config) for config in CONFIGS],"limitations":["Generic Yosys cells are not FPGA LUT, flip-flop, DSP, or BRAM utilization.","No technology mapping, placement, routing, clock constraint, power, or timing analysis is performed.","Counts compare elaborated parameterizations only and are tool-version dependent."]}
    Path(args.output).write_text(json.dumps(report,indent=2,sort_keys=True)+"\n")
if __name__=="__main__":main()
