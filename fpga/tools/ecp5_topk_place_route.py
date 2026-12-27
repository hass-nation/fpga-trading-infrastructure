#!/usr/bin/env python3
"""Matched, registered top-K-only ECP5 scan harness timing experiment."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile

from compare_score_routes import critical_path, RESOURCES

ROOT=Path(__file__).resolve().parents[2]
TOP="ecp5_topk_target"
SOURCES=["fpga/rtl/top_k_selector.sv","fpga/rtl/top_k_parallel.sv","fpga/target/ecp5_topk_target.sv"]
TARGET={"device":"LFE5U-85F","package":"CABGA381","speed":6}
CONSTRAINT=30

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--seed",type=int,choices=(1,2),required=True);p.add_argument("--variant",choices=("reference","parallel"),required=True)
    p.add_argument("--output",type=Path,required=True);p.add_argument("--raw-report",type=Path,required=True);a=p.parse_args()
    with tempfile.TemporaryDirectory(prefix="topk-route-") as tmp:
        net,conf,rawfile=(Path(tmp)/x for x in ("design.json","design.config","raw.json"))
        subprocess.run(["yosys","-q","-p",f'read_verilog -sv {" ".join(SOURCES)}; chparam -set PARALLEL_TOPK {int(a.variant=="parallel")} {TOP}; synth_ecp5 -top {TOP} -json "{net}"; check -assert'],cwd=ROOT,check=True)
        subprocess.run(["nextpnr-ecp5","--85k","--package","CABGA381","--speed","6","--freq",str(CONSTRAINT),"--seed",str(a.seed),
                        "--timing-allow-fail","--lpf-allow-unconstrained","--json",str(net),"--textcfg",str(conf),"--report",str(rawfile)],cwd=ROOT,check=True)
        raw=json.loads(rawfile.read_text());a.raw_report.write_bytes(rawfile.read_bytes())
        if len(raw["fmax"])!=1:raise ValueError("expected one routed clock")
        clock,timing=next(iter(raw["fmax"].items()))
        if abs(timing["constraint"]-CONSTRAINT)>0.01 or timing["achieved"]<=0:raise ValueError("unexpected clock")
        version=subprocess.run(["nextpnr-ecp5","--version"],text=True,capture_output=True,check=True)
        result={"schema":"ecp5-topk-route-v1","top":TOP,"target":TARGET,"variant":a.variant,"seed":a.seed,
            "parameters":{"width":32,"id_width":96,"k":4,"venue_payload_bits":32},
            "tools":{"yosys":subprocess.check_output(["yosys","-V"],text=True).strip(),"nextpnr":(version.stdout or version.stderr).strip()},
            "source_sha256":{f:hashlib.sha256((ROOT/f).read_bytes()).hexdigest() for f in SOURCES},
            "clock":clock,"constraint_mhz":timing["constraint"],"achieved_mhz":timing["achieved"],"timing_met":timing["achieved"]>=CONSTRAINT,
            "resources":{k:raw["utilization"][k]["used"] for k in RESOURCES},
            "critical_path":critical_path(raw,clock),"text_config_sha256":hashlib.sha256(conf.read_bytes()).hexdigest(),
            "limits":["Scan harness includes input/output registers; unconstrained external pins. Not physical FPGA performance."]}
        a.output.write_text(json.dumps(result,indent=2)+"\n")
        print(json.dumps(result,indent=2))
        if not result["timing_met"]:raise RuntimeError("30 MHz top-K target missed (report retained)")
if __name__=="__main__":main()
