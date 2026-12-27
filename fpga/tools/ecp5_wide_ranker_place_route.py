#!/usr/bin/env python3
"""Integrated wide-ranker open-source implementation at one fixed seed."""
import argparse
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOP = "ecp5_wide_ranker_target"
SOURCES = [
    "fpga/rtl/wide_market_frame_decoder.sv", "fpga/rtl/stream_fifo.sv",
    "fpga/rtl/opportunity_rank_core.sv", "fpga/rtl/pipelined_saturating_score.sv",
    "fpga/rtl/top_k_selector.sv", "fpga/rtl/top_k_parallel.sv", "fpga/rtl/wide_streaming_opportunity_ranker.sv",
    "fpga/target/ecp5_wide_ranker_target.sv",
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="wide-ranker-pnr-") as tmp:
        netlist, config, report = (Path(tmp) / x for x in ("design.json", "design.config", "report.json"))
        subprocess.run(["yosys", "-q", "-p",
                        f'read_verilog -sv {" ".join(SOURCES)}; synth_ecp5 -top {TOP} -json "{netlist}"'],
                       cwd=ROOT, check=True)
        subprocess.run(["nextpnr-ecp5", "--85k", "--package", "CABGA381", "--speed", "6",
                        "--freq", "20", "--seed", "1", "--timing-allow-fail", "--lpf-allow-unconstrained",
                        "--json", str(netlist), "--textcfg", str(config), "--report", str(report)],
                       cwd=ROOT, check=True)
        raw = json.loads(report.read_text())
        clocks = raw["fmax"]
        if len(clocks) != 1:
            raise RuntimeError(f"expected exactly one clock, got {list(clocks)}")
        clock, timing = next(iter(clocks.items()))
        if timing["achieved"] <= 0 or abs(timing["constraint"] - 20) > 0.01:
            raise RuntimeError("invalid timing report")
        nextpnr_version = subprocess.run(["nextpnr-ecp5", "--version"], check=True,
                                         capture_output=True, text=True)
        result = {
            "schema": "ecp5-wide-ranker-pnr-v1",
            "target": {"family": "ECP5", "device": "LFE5U-85F", "package": "CABGA381", "speed": 6},
            "top": TOP, "seed": 1, "clock": clock,
            "tools": {"yosys": subprocess.check_output(["yosys", "-V"], text=True).strip(),
                      "nextpnr": (nextpnr_version.stdout or nextpnr_version.stderr).strip()},
            "parameters": {"WIDTH": 32, "K": 4, "FIFO_DEPTH": 4},
            "constraint_mhz": timing["constraint"], "achieved_mhz": timing["achieved"],
            "timing_met": timing["achieved"] >= timing["constraint"],
            "utilization": raw["utilization"],
            "source_sha256": {p: hashlib.sha256((ROOT / p).read_bytes()).hexdigest() for p in SOURCES},
            "text_config_sha256": hashlib.sha256(config.read_bytes()).hexdigest(),
            "limits": ["Scan harness includes input/output registers in timing and resources.",
                       "One seed, generic unconstrained pins, no board or physical timing measurements.",
                       "Reported timing may miss the 20 MHz target; no sign-off implied."],
        }
    args.output.write_text(json.dumps(result, indent=2) + "\n")
    print(f"Wide ranker placed/routed: {result['achieved_mhz']:.2f} MHz, target met: {result['timing_met']}")


if __name__ == "__main__":
    main()
