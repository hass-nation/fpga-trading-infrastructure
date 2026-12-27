#!/usr/bin/env python3
"""Comb comparator identity and bounded actual legacy/parallel selector miter."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[2]
SOURCES=["fpga/rtl/top_k_selector.sv","fpga/rtl/top_k_parallel.sv","fpga/formal/top_k_parallel_formal.sv"]

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--output",required=True,type=Path);a=p.parse_args()
    lower="chformal -lower; " if "-lower" in subprocess.check_output(["yosys","-Q","-p","help chformal"],text=True) else ""
    def check(top,params,flow,timeout):
        chparam=" ".join(f"-set {k} {v}" for k,v in params.items())
        cmd=f"read_verilog -formal -sv {' '.join(SOURCES)}; chparam {chparam} {top}; prep -top {top} -flatten; {lower}{flow}"
        r=subprocess.run(["yosys","-Q","-p",cmd],cwd=ROOT,text=True,capture_output=True,timeout=timeout+30)
        if r.returncode or "SUCCESS" not in r.stdout:raise RuntimeError(f"{top} {params} failed\n{r.stdout[-12000:]}\n{r.stderr}")
    comb=[];seq=[]
    for width,chunk in ((5,3),(17,16),(96,16),(384,16)):
        check("top_k_key_compare_formal",{"P":width,"C":chunk},"opt; sat -set-def-inputs -prove-asserts -verify -timeout 45",45)
        comb.append({"key_width":width,"chunk":chunk,"universal_bit_pattern_equivalence":True})
        print(f"PASS universal key comparator width={width} chunk={chunk}",flush=True)
    for w,i,k in ((2,2,2),(2,2,3),(3,3,2)):
        check("top_k_parallel_formal",{"W":w,"I":i,"K":k},
            "async2sync; memory_map; opt; dffunmap; sat -seq 8 -set-init-zero -set-def-inputs -set-at 1 reset_n 0 -prove-asserts -verify -timeout 120",120)
        seq.append({"width":w,"id_width":i,"k":k,"steps":8,"proved_within_bound":True})
        print(f"PASS bounded actual top-K miter W={w} I={i} K={k} steps=8",flush=True)
    a.output.write_text(json.dumps({"schema":"parallel-topk-formal-v1","combinational":comb,"sequential":seq,
        "tool":subprocess.check_output(["yosys","-V"],text=True).strip(),
        "source_sha256":{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in SOURCES},
        "limits":["Universal standalone unsigned key identity; whole-selector sequential cases small-width and eight-step bounded checks, not induction."]},indent=2)+"\n")
if __name__=="__main__":main()
