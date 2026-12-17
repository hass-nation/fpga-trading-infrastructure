from pathlib import Path
from xml.etree import ElementTree
from cocotb_tools.runner import get_runner

root = Path(__file__).resolve().parents[2]
runner = get_runner("verilator")
runner.build(
    sources=[root / "fpga/rtl/saturating_score_pipeline.sv"],
    hdl_toplevel="saturating_score_pipeline",
    parameters={"WIDTH": 64, "ID_WIDTH": 16},
    build_dir=root / "cocotb_build",
    always=True,
)
results=runner.test(
    hdl_toplevel="saturating_score_pipeline",
    test_module="test_score_pipeline",
    test_dir=Path(__file__).parent,
    build_dir=root / "cocotb_build",
)
if results is None or any(case.find("failure") is not None or case.find("error") is not None for case in ElementTree.parse(results).iter("testcase")):
    raise SystemExit("cocotb reported a failed test")
