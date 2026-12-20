#!/usr/bin/env python3
import argparse, hashlib, json, subprocess, tempfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
DESIGNS=(
 {"name":"two_register","top":"ecp5_score_target","constraint":5,"latency_cycles":2,"sources":(ROOT/"fpga/rtl/saturating_score_pipeline.sv",ROOT/"fpga/target/ecp5_score_target.sv")},
 {"name":"six_register_arithmetic","top":"ecp5_pipelined_score_target","constraint":30,"latency_cycles":6,"sources":(ROOT/"fpga/rtl/pipelined_saturating_score.sv",ROOT/"fpga/target/ecp5_pipelined_score_target.sv")},)

def version(command):
 result=subprocess.run(command,check=True,text=True,capture_output=True);return(result.stdout or result.stderr).splitlines()[0].strip()
def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def implement(design,work):
 netlist,config,raw_report,log=(work/name for name in("design.json","design.config","nextpnr-report.json","nextpnr.log"))
 sources=" ".join(f'"{source}"' for source in design["sources"])
 subprocess.run(["yosys","-q","-p",f'read_verilog -sv {sources}; synth_ecp5 -top {design["top"]} -json "{netlist}"'],check=True)
 subprocess.run(["nextpnr-ecp5","-q","--85k","--package","CABGA381","--speed","6","--freq",str(design["constraint"]),"--seed","1","--json",str(netlist),"--textcfg",str(config),"--report",str(raw_report),"--lpf-allow-unconstrained","--log",str(log)],check=True)
 raw=json.loads(raw_report.read_text());clock=next(iter(raw["fmax"].values()));resources={}
 for source,name in(("TRELLIS_COMB","logic_cells"),("TRELLIS_FF","flip_flops"),("MULT18X18D","multipliers_18x18"),("DP16KD","block_ram_18k"),("TRELLIS_IO","io_cells")):resources[name]=raw["utilization"][source]
 return{"name":design["name"],"top":design["top"],"score_width":32,"latency_cycles":design["latency_cycles"],"initiation_interval":1,"source_sha256":{str(path.relative_to(ROOT)):digest(path)for path in design["sources"]},"implementation":{"seed":1,"constraint_mhz":clock["constraint"],"achieved_mhz":clock["achieved"],"timing_met":clock["achieved"]>=clock["constraint"],"text_config_sha256":digest(config)},"resources":resources}
def main():
 parser=argparse.ArgumentParser();parser.add_argument("--output",required=True);args=parser.parse_args()
 with tempfile.TemporaryDirectory(prefix="ecp5-place-route-")as temporary:
  root=Path(temporary);configurations=[]
  for design in DESIGNS:
   work=root/design["name"];work.mkdir();configurations.append(implement(design,work))
  report={"schema":"ecp5-architecture-comparison-v2","flow":"yosys_synth_ecp5_then_nextpnr_ecp5","tools":{"yosys":version(["yosys","-V"]),"nextpnr":version(["nextpnr-ecp5","--version"])},"target":{"family":"ECP5","device":"LFE5U-85F","package":"CABGA381","speed_grade":"6"},"configurations":configurations,"limitations":["These are open-source place-and-route estimates for one seed, not vendor sign-off.","Self-stimulus wrappers are implementation harnesses, not pin-constrained board designs.","No configuration was loaded onto hardware; power, signal integrity, and physical latency are unmeasured."]}
  Path(args.output).write_text(json.dumps(report,indent=2)+"\n")
if __name__=="__main__":main()
