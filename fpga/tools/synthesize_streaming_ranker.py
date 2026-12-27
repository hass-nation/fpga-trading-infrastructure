#!/usr/bin/env python3
"""Generate ECP5-mapped primitive counts, without asserting timing closure."""
import argparse
import collections
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCES = [
    "fpga/rtl/binary_message_decoder.sv",
    "fpga/rtl/pipelined_saturating_score.sv",
    "fpga/rtl/top_k_selector.sv", "fpga/rtl/top_k_parallel.sv",
    "fpga/rtl/opportunity_rank_core.sv",
    "fpga/rtl/streaming_opportunity_ranker.sv",
]
TOP = "streaming_opportunity_ranker"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="stream-synth-") as tmp:
        netlist = Path(tmp) / "mapped.json"
        read = " ".join(f'"{ROOT / source}"' for source in SOURCES)
        subprocess.run(
            ["yosys", "-Q", "-p",
             f'read_verilog -sv {read}; hierarchy -check -top {TOP}; '
             f'synth_ecp5 -top {TOP} -json "{netlist}"; check -assert'],
            cwd=ROOT, check=True,
        )
        mapped = json.loads(netlist.read_text())
        cells = collections.Counter(c["type"] for c in mapped["modules"][TOP]["cells"].values()
                                    if c["type"] != "$scopeinfo")
        if not cells or any(c.startswith("$") for c in cells):
            raise RuntimeError("empty or unmapped design")
    report = {
        "schema": "streaming-ranker-ecp5-mapped-v1",
        "tool": subprocess.run(["yosys", "-V"], check=True, capture_output=True, text=True).stdout.strip(),
        "top": TOP,
        "parameters": {"WIDTH": 32, "K": 4},
        "source_sha256": {s: hashlib.sha256((ROOT / s).read_bytes()).hexdigest() for s in SOURCES},
        "mapped_primitive_counts": dict(sorted(cells.items())),
        "total_mapped_cells": sum(cells.values()),
        "limits": ["Technology-mapped synthesis only; no place-and-route or timing closure.",
                   "No board pin constraints, clock constraint, power or physical measurements.",
                   "Byte ingress accepts at most one byte per cycle; one 38-byte frame plus descriptor join per candidate."],
    }
    args.output.write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
