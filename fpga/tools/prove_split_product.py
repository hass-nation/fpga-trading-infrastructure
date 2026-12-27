#!/usr/bin/env python3
"""Bounded equivalence of registered signed partial products under arbitrary enables."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[2]
SOURCES=["fpga/rtl/pipelined_saturating_score.sv","fpga/formal/score_split_product_formal.sv"]

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",required=True,type=Path)
    args=parser.parse_args()
    help_text=subprocess.check_output(["yosys","-Q","-p","help chformal"],text=True)
    lower="chformal -lower; " if "-lower" in help_text else ""
    cases=[]
    for width in (2,3,4,5,6):
        cmd=(f"read_verilog -formal -sv {' '.join(SOURCES)}; "
             f"chparam -set W {width} score_split_product_formal; "
             f"prep -top score_split_product_formal -flatten; {lower}opt; "
             "sat -seq 7 -set-init-zero -set-def-inputs -prove-asserts -verify -timeout 60")
        result=subprocess.run(["yosys","-Q","-p",cmd],cwd=ROOT,text=True,capture_output=True,timeout=90)
        if result.returncode or "SUCCESS" not in result.stdout:
            raise RuntimeError(f"split product width {width} failed\n{result.stdout[-10000:]}\n{result.stderr}")
        print(f"PASS bounded split product width={width} steps=7 arbitrary_enables=1",flush=True)
        cases.append({"width":width,"clock_steps":7,"arbitrary_enables":True,"proved_within_bound":True})
    args.output.write_text(json.dumps({"schema":"split-product-bounded-v1","cases":cases,
        "source_sha256":{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in SOURCES},
        "tool":subprocess.check_output(["yosys","-V"],text=True).strip(),
        "limits":["Bounded seven-step proof with zero-initialized registers at small widths. Full score pipeline uses oracle simulation."]},indent=2)+"\n")

if __name__=="__main__":main()
