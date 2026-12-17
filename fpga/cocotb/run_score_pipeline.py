from pathlib import Path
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
runner.test(
    hdl_toplevel="saturating_score_pipeline",
    test_module="test_score_pipeline",
    test_dir=Path(__file__).parent,
    build_dir=root / "cocotb_build",
)
