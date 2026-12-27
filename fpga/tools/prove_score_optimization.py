#!/usr/bin/env python3
"""Bounded SAT check of the actual old/new RTL, not an unbounded proof."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[2]
SOURCES=["fpga/rtl/pipelined_saturating_score.sv","fpga/formal/score_optimization_formal.sv"]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",type=Path,required=True)
    args=parser.parse_args()
    help_text=subprocess.check_output(["yosys","-Q","-p","help chformal"],text=True)
    lower="chformal -lower; " if "-lower" in help_text else ""
    cases=[]
    clamp_cases=[]
    for width in (8,16,32,64):
        commands=(f"read_verilog -formal -sv {' '.join(SOURCES)}; "
                  f"chparam -set W {width} score_clamp_formal; "
                  f"prep -top score_clamp_formal -flatten; {lower}opt; "
                  "sat -set-def-inputs -prove-asserts -verify -timeout 30")
        result=subprocess.run(["yosys","-Q","-p",commands],cwd=ROOT,text=True,capture_output=True,timeout=60)
        if result.returncode or "SUCCESS" not in result.stdout:
            raise RuntimeError(f"clamp width {width} proof failed\n{result.stdout[-12000:]}\n{result.stderr}")
        clamp_cases.append({"width":width,"all_full_precision_bit_patterns":True})
        print(f"PASS universal sign-extension clamp identity width={width}",flush=True)
    for width in (2,3):
        commands=(f"read_verilog -formal -sv {' '.join(SOURCES)}; "
                  f"chparam -set W {width} score_optimization_formal; "
                  f"prep -top score_optimization_formal -flatten; {lower}async2sync; memory_map; opt; dffunmap; "
                  "sat -seq 10 -set-init-zero -set-def-inputs -set reset_n 1 -set-at 1 reset_n 0 "
                  "-prove-asserts -verify -timeout 120")
        result=subprocess.run(["yosys","-Q","-p",commands],cwd=ROOT,text=True,capture_output=True,timeout=180)
        if result.returncode or "SUCCESS" not in result.stdout:
            raise RuntimeError(f"width {width} proof failed\n{result.stdout[-12000:]}\n{result.stderr}")
        cases.append({"width":width,"clock_steps":10,"proved_within_bound":True})
        print(f"PASS bounded scorer equivalence width={width} steps=10",flush=True)
    args.output.write_text(json.dumps({"schema":"score-optimization-bounded-equivalence-v1","cases":cases,"combinational_clamp_cases":clamp_cases,
        "tool":subprocess.check_output(["yosys","-V"],text=True).strip(),
        "source_sha256":{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in SOURCES},
        "properties":["cycle-level ready/valid","valid score, sticky saturation, metadata","accept, emit, stall, saturation counters"],
        "limits":["Sequential miter is small-width, ten steps, initial reset followed by arbitrary inputs; not induction or full-width pipeline proof.","Combinational clamp identity covers all full-precision result patterns at each stated width; isolated property, not full pipeline."]},indent=2)+"\n")


if __name__=="__main__":main()
