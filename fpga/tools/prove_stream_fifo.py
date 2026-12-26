#!/usr/bin/env python3
"""Bounded FIFO safety proof using Yosys SAT, not unbounded induction."""
import argparse
import json
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    cases = []
    # New Yosys versions represent immediate assertions as $check cells.
    # Older versions emit $assert directly and do not implement -lower.
    help_text = subprocess.check_output(["yosys", "-Q", "-p", "help chformal"], text=True)
    lower = "chformal -lower; " if "-lower" in help_text else ""
    for depth in (2, 3, 4):
        # State is reset on the first step. Arbitrary push/pop/data afterwards.
        # Explicit async conversion makes this a clock-step bounded check.
        commands = (
            "read_verilog -formal -sv fpga/rtl/stream_fifo.sv fpga/formal/stream_fifo_formal.sv; "
            f"chparam -set DEPTH {depth} stream_fifo_formal; "
            f"prep -top stream_fifo_formal -flatten; {lower}async2sync; "
            "memory_map; opt; dffunmap; "
            "sat -seq 16 -set-init-zero -set-def-inputs -set reset_n 1 -set-at 1 reset_n 0 "
            "-prove-asserts -verify"
        )
        result = subprocess.run(["yosys", "-Q", "-p", commands], cwd=ROOT, text=True,
                                capture_output=True)
        if result.returncode or "SUCCESS" not in result.stdout:
            raise RuntimeError(f"depth {depth} proof failed\n{result.stdout}\n{result.stderr}")
        cases.append({"depth": depth, "data_bits": 3, "bound_clock_steps": 16,
                      "proved_within_bound": True})
    args.output.write_text(json.dumps({
        "schema": "stream-fifo-bounded-safety-v1",
        "tool": subprocess.check_output(["yosys", "-V"], text=True).strip(),
        "cases": cases,
        "properties": ["occupancy bounds", "ready/valid contract", "FIFO order and output stability"],
        "limitations": ["bounded proof, not induction", "single clock; no CDC", "small data widths"],
    }, indent=2) + "\n")
    print("PASS bounded FIFO safety proof depths 2, 3, 4")


if __name__ == "__main__":
    main()
