#!/usr/bin/env python3
"""Verify parallel top-K does not change any end-to-end RTL timing sample."""
import argparse
import hashlib
import json
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for arg in ("baseline","baseline-samples","parallel","parallel-samples","output"):p.add_argument("--"+arg,required=True,type=Path)
    a=p.parse_args();base=json.loads(a.baseline.read_text());par=json.loads(a.parallel.read_text())
    if base.get("parallel_topk") or not par.get("parallel_topk") or base.get("split_products")!=par.get("split_products"):
        raise ValueError("unexpected compile-time variants")
    for r,fn in ((base,a.baseline_samples),(par,a.parallel_samples)):
        expected=r["parallel_topk"]
        if ("fpga/rtl/top_k_parallel.sv" in r["compiled_sources"])!=expected or ("fpga/rtl/top_k_selector.sv" in r["compiled_sources"])==expected or r["defines"]!=(["-DFPGA_PARALLEL_TOPK"] if expected else []):
            raise ValueError("incorrect selector source binding")
        if r["total_frames"]!=4608 or len(r["cases"])!=18 or hashlib.sha256(fn.read_bytes()).hexdigest()!=r["samples_sha256"]:
            raise ValueError("incomplete/mismatched latency data")
    if any(base[k]!=par[k] for k in ("source_sha256","simulator","cases")) or a.baseline_samples.read_bytes()!=a.parallel_samples.read_bytes():
        raise RuntimeError("parallel selector changed RTL timing")
    result={"schema":"parallel-topk-latency-equivalence-v1","split_products":base["split_products"],"cases":18,"frames":4608,"byte_identical_samples":True,
            "samples_sha256":base["samples_sha256"],"source_sha256":base["source_sha256"]}
    a.output.write_text(json.dumps(result,indent=2)+"\n");print("PASS 4608 byte-identical CDC timestamp rows, 18 matched cases",flush=True)
if __name__=="__main__":main()
