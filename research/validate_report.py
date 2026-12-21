#!/usr/bin/env python3
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / "research" / "technical_report.md"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def main():
    text = REPORT.read_text(encoding="utf-8")
    required_sections = [
        "## Abstract", "## Research questions", "## Related work",
        "## System architecture", "## Exchange and market data",
        "## Network simulation methodology", "## FPGA accelerator",
        "## Verification methodology", "## Experimental design",
        "## Results", "## Architectural trade-offs", "## Limitations",
        "## Future research", "## References",
    ]
    for section in required_sections:
        require(section in text, f"missing section: {section}")

    benchmarks = json.loads((ROOT / "benchmarks/reports/ci_baseline.json").read_text())
    resources = json.loads((ROOT / "fpga/reports/yosys_resource_scaling.json").read_text())
    scenario = json.loads((ROOT / "scenario/reports/ci_baseline.json").read_text())
    congestion = json.loads((ROOT / "experiments/reports/congestion_opportunity.json").read_text())
    stages = json.loads((ROOT / "experiments/reports/stage_latency.json").read_text())
    precision = json.loads((ROOT / "experiments/reports/fixed_point_sensitivity.json").read_text())
    ecp5 = json.loads((ROOT / "fpga/reports/ecp5_place_route.json").read_text())
    factorial = json.loads((ROOT / "experiments/reports/network_factorial.json").read_text())
    leg_risk = json.loads((ROOT / "experiments/reports/leg_risk.json").read_text())
    recovery = json.loads((ROOT / "experiments/reports/execution_recovery.json").read_text())
    session = json.loads((ROOT / "experiments/reports/execution_session.json").read_text())
    for result in benchmarks["results"]:
        for implementation in ("optimized", "reference"):
            p50 = result[implementation]["latency"]["p50"]
            require(f"{p50:,}" in text, f"report omits benchmark p50 {p50}")
    for configuration in resources["configurations"]:
        cells = configuration["statistics"]["cells"]
        require(f"{cells:,}" in text, f"report omits cell count {cells}")
    require(str(scenario["simulation_end_ns"]) in text, "report omits scenario end time")
    require(str(scenario["fabric"]["delivered"]) in text, "report omits delivered count")
    for case in congestion["cases"]:
        require(f'{case["quote_latency_ns"]["p99"]:,}' in text, "report omits congestion p99")
    for stage in stages["stages"]:
        require(f'{stage["p99"]:,}' in text, "report omits stage p99")
    for configuration in precision["configurations"]:
        require(f'{configuration["pairwise_concordance"]:.6f}' in text, "report omits ranking concordance")
    for configuration in ecp5["configurations"]:
        require(f'{configuration["implementation"]["achieved_mhz"]:.3f}' in text, "report omits ECP5 timing estimate")
        for resource in configuration["resources"].values():
            require(f'{resource["used"]:,}' in text, "report omits ECP5 resource usage")
    for factor in factorial["effects"].values():
        for level in factor:
            require(f'{level["latency_ns"]["p99"]:,}' in text, "report omits factorial p99")
    for case in leg_risk["cases"]:
        require(f'{case["exposure_duration_ns"]:,}' in text, "report omits leg-risk duration")
        if case["policy"] == "hedge":
            require(str(case["hedge_slippage"]) in text, "report omits hedge slippage")
    for case in recovery["cases"]:
        require(f'{case["completion_ns"]:,}' in text, "report omits recovery completion time")
    require(str(session["record_bytes"]) in text, "report omits session record size")
    for case in session["cases"]:
        require(str(case["expected_sequence"]) in text, "report omits session sequence")
    require("No measured answer" in text, "report must identify unanswered questions")
    require(text.count("https://") >= 7, "too few primary-source links")
    print("research report validated against checked evidence")


if __name__ == "__main__":
    main()
