#!/usr/bin/env python3
import argparse
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
RTL = ROOT / "fpga" / "rtl" / "saturating_score_pipeline.sv"
TOP = ROOT / "fpga" / "target" / "ecp5_score_target.sv"


def version(command):
    result = subprocess.run(command, check=True, text=True, capture_output=True)
    return (result.stdout or result.stderr).splitlines()[0].strip()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="ecp5-place-route-") as temporary:
        work = Path(temporary)
        netlist, config, raw_report, log = (work / name for name in
            ("design.json", "design.config", "nextpnr-report.json", "nextpnr.log"))
        subprocess.run(["yosys", "-q", "-p",
            f'read_verilog -sv "{RTL}" "{TOP}"; synth_ecp5 -top ecp5_score_target -json "{netlist}"'],
            check=True)
        subprocess.run(["nextpnr-ecp5", "-q", "--85k", "--package", "CABGA381",
            "--speed", "6", "--freq", "5", "--seed", "1", "--json", str(netlist),
            "--textcfg", str(config), "--report", str(raw_report),
            "--lpf-allow-unconstrained", "--log", str(log)], check=True)
        raw = json.loads(raw_report.read_text())
        clock = next(iter(raw["fmax"].values()))
        resources = {}
        for source, name in (("TRELLIS_COMB", "logic_cells"), ("TRELLIS_FF", "flip_flops"),
                             ("MULT18X18D", "multipliers_18x18"), ("DP16KD", "block_ram_18k"),
                             ("TRELLIS_IO", "io_cells")):
            resources[name] = raw["utilization"][source]
        report = {
            "schema": "ecp5-place-route-v1",
            "flow": "yosys_synth_ecp5_then_nextpnr_ecp5",
            "tools": {"yosys": version(["yosys", "-V"]),
                      "nextpnr": version(["nextpnr-ecp5", "--version"])},
            "target": {"family": "ECP5", "device": "LFE5U-85F", "package": "CABGA381",
                       "speed_grade": "6"},
            "design": {"top": "ecp5_score_target", "score_width": 32,
                       "source_sha256": {str(path.relative_to(ROOT)): digest(path) for path in (RTL, TOP)}},
            "implementation": {"seed": 1, "constraint_mhz": clock["constraint"],
                               "achieved_mhz": clock["achieved"], "timing_met": clock["achieved"] >= clock["constraint"],
                               "text_config_sha256": digest(config)},
            "resources": resources,
            "limitations": [
                "This is open-source place-and-route estimation for a named device, not a vendor sign-off result.",
                "The self-stimulus wrapper is an implementation harness, not a pin-constrained board design.",
                "No bitstream was loaded onto physical hardware; power and signal integrity are unmeasured.",
            ],
        }
        Path(args.output).write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
