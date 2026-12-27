#!/usr/bin/env python3
"""Bounded FIFO conservation/order plus synthesized combinational cone audit."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
SOURCES=["fpga/rtl/registered_ready_fifo.sv","fpga/formal/registered_ready_fifo_formal.sv"]

def structural_audit(module):
    # For proc/opt netlists, outputs of sequential cells terminate a cone.
    # Every other output is conservatively dependent on *all* cell inputs.
    drivers={}
    for name,c in module["cells"].items():
        typ=c["type"].lower()
        sequential=typ.startswith(("$dff","$adff","$sdff","$aldff","$dlatch","$adlatch"))
        inputs=[bit for port,d in c.get("port_directions",{}).items() if d=="input" for bit in c["connections"][port]]
        for port,d in c.get("port_directions",{}).items():
            if d=="output":
                for bit in c["connections"][port]:
                    if isinstance(bit,int):
                        if bit in drivers:raise ValueError("multiple drivers")
                        drivers[bit]=(name,[] if sequential else inputs,sequential)
    def leaves(signal):
        stack=list(module["ports"][signal]["bits"]);seen=set();leaf=set()
        while stack:
            b=stack.pop()
            if b in seen or not isinstance(b,int):continue
            seen.add(b)
            if b not in drivers or drivers[b][2]:leaf.add(b)
            else:stack.extend(drivers[b][1])
        return leaf
    level=set(module["ports"]["level"]["bits"])
    ready=leaves("in_ready");valid=leaves("out_valid")
    payload=leaves("out_data")
    forbidden={b for p in ("out_ready","in_valid","in_data") for b in module["ports"][p]["bits"]}
    if not ready or not valid or not ready<=level or not valid<=level or (ready|valid|payload)&forbidden:
        raise ValueError("non-registered ready/valid or fallthrough payload dependency")
    if any(b not in drivers or not drivers[b][2] for b in ready|valid|payload):
        raise ValueError("ready/valid/data cone reaches non-sequential primary input")
    return {"ready_leaves":len(ready),"valid_leaves":len(valid),"payload_leaves":len(payload),
            "ready_and_valid_occupancy_only":True,"no_combinational_offer_or_sink_path":True}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--output",required=True,type=Path);a=p.parse_args()
    help_text=subprocess.check_output(["yosys","-Q","-p","help chformal"],text=True)
    lower="chformal -lower; " if "-lower" in help_text else ""
    cases=[];audits=[]
    for width in (1,3,8):
        cmd=(f"read_verilog -formal -sv {' '.join(SOURCES)}; chparam -set W {width} registered_ready_fifo_formal; "
             f"prep -top registered_ready_fifo_formal -flatten; {lower}async2sync; memory_map; opt; dffunmap; "
             "sat -seq 20 -set-init-zero -set-def-inputs -set-at 1 reset_n 0 -prove-asserts -verify -timeout 90")
        r=subprocess.run(["yosys","-Q","-p",cmd],cwd=ROOT,text=True,capture_output=True,timeout=120)
        if r.returncode or "SUCCESS" not in r.stdout:raise RuntimeError(f"width {width} failed\n{r.stdout[-12000:]}\n{r.stderr}")
        cases.append({"width":width,"steps":20,"arbitrary_reset_enable_data":True,"proved_within_bound":True})
        print(f"PASS bounded registered-ready FIFO W={width} steps=20",flush=True)
    for width in (1,8,32,385):
        with tempfile.TemporaryDirectory(prefix="ready-cone-") as tmp:
            path=Path(tmp)/"netlist.json"
            subprocess.run(["yosys","-q","-p",f'read_verilog -sv {SOURCES[0]}; chparam -set WIDTH {width} registered_ready_fifo; hierarchy -top registered_ready_fifo; proc; opt; check -assert; write_json "{path}"'],cwd=ROOT,check=True)
            audit=structural_audit(json.loads(path.read_text())["modules"]["registered_ready_fifo"])
            audits.append({"width":width,**audit})
            print(f"PASS registered cone audit W={width}",flush=True)
    a.output.write_text(json.dumps({"schema":"registered-ready-fifo-proof-v1","bounded_cases":cases,"structural_audits":audits,
        "tool":subprocess.check_output(["yosys","-V"],text=True).strip(),
        "source_sha256":{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in SOURCES},
        "limits":["Small-width 20-step bounded sequential proof, not induction. Structural audit covers proc/opt netlist, not physical timing."]},indent=2)+"\n")
if __name__=="__main__":main()
