#!/usr/bin/env python3
"""Check paired raw latency rows; exact +1 clock/unchanged join in unstalled cases."""
import argparse
import csv
import hashlib
import json
from pathlib import Path

FIELDS=("cdc_depth","rx_period_ps","rank_period_ps","profile","sequence")
TIMES=("sop_ps","last_rx_ps","join_ps","rank_ps")

def read(report_path,samples_path,registered):
    r=json.loads(report_path.read_text())
    if r.get("registered_ready")!=registered or not r["parallel_topk"] or r["total_frames"]!=4608 or len(r["cases"])!=18:
        raise ValueError("unexpected mode or incomplete report")
    used=r["compiled_sources"]
    if ("fpga/rtl/registered_rank_core.sv" in used)!=registered or ("fpga/rtl/registered_ready_fifo.sv" in used)!=registered or ("fpga/rtl/opportunity_rank_core.sv" in used)==registered or "fpga/rtl/top_k_parallel.sv" not in used or r["defines"]!=["-DFPGA_PARALLEL_TOPK"]:
        raise ValueError("wrong bound implementation")
    if hashlib.sha256(samples_path.read_bytes()).hexdigest()!=r["samples_sha256"]:raise ValueError("sample hash mismatch")
    groups={}
    with samples_path.open(newline="") as f:
        for row in csv.DictReader(f):
            key=tuple(int(row[k]) for k in FIELDS[:-1]);items=groups.setdefault(key,[])
            seq=int(row["sequence"]);times=tuple(int(row[t]) for t in TIMES)
            if seq!=len(items)+1 or not 0<times[0]<times[1]<times[2]<times[3] or (items and any(x<=y for x,y in zip(times,items[-1]))):raise ValueError("raw sample ordering")
            if (times[3]-times[2])%key[2]:raise ValueError("noninteger rank clocks")
            items.append(times)
    if len(groups)!=18 or any(len(x)!=256 for x in groups.values()):raise ValueError("missing case or rows")
    meta={(c["cdc_depth"],c["rx_period_ps"],c["rank_period_ps"],int(c["profile"]=="stressed")):c for c in r["cases"]}
    if set(meta)!=set(groups):raise ValueError("case metadata mismatch")
    return r,groups,meta

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for x in ("baseline","baseline-samples","buffered","buffered-samples","output"):p.add_argument("--"+x,type=Path,required=True)
    a=p.parse_args()
    base,bg,bm=read(a.baseline,a.baseline_samples,False);after,ag,am=read(a.buffered,a.buffered_samples,True)
    if set(bg)!=set(ag) or any(base[k]!=after[k] for k in ("split_products","simulator","source_sha256")):
        raise ValueError("noncomparable source, mode or simulator")
    pairs=[]
    for key,b in sorted(bg.items()):
        d=ag[key];x,y=bm[key],am[key];period=key[2];profile=key[3]
        deltas=[(r[3]-r[2])-(s[3]-s[2]) for s,r in zip(b,d)]
        if profile==0:
            if any(s[:3]!=r[:3] or r[3]-s[3]!=period for s,r in zip(b,d)):
                raise RuntimeError(f"continuous timing contract failed {key}")
            if x["join_frames_per_s"]!=y["join_frames_per_s"]:
                raise RuntimeError("unexpected sustained join throughput change")
        pairs.append({"cdc_depth":key[0],"rx_period_ps":key[1],"rank_period_ps":period,"profile":x["profile"],"frames":len(b),
                      "join_to_rank_delta_ps":{"min":min(deltas),"max":max(deltas)},
                      "join_rate_before":x["join_frames_per_s"],"join_rate_after":y["join_frames_per_s"],
                      "p99_sop_to_rank_before_ps":x["latency"]["sop_to_rank"]["p99_ps"],"p99_sop_to_rank_after_ps":y["latency"]["sop_to_rank"]["p99_ps"],
                      "batch_duration_before_ps":x["batch_duration_ps"],"batch_duration_after_ps":y["batch_duration_ps"],
                      "rx_stalls_before":x["rx_word_stall_cycles"],"rx_stalls_after":y["rx_word_stall_cycles"]})
    result={"schema":"registered-ready-latency-ab-v1","split_products":base["split_products"],"cases":pairs,
            "compared_frames":sum(p["frames"] for p in pairs),"continuous_frames":sum(p["frames"] for p in pairs if p["profile"]=="continuous"),
            "continuous_join_unchanged":True,"continuous_extra_rank_cycles":1,"source_sha256":base["source_sha256"],
            "limits":["Fixed digital clocks and synthetic framing, not device throughput. Stressed deltas are measured and reported, not assumed."]}
    a.output.write_text(json.dumps(result,indent=2)+"\n")
    print("PASS matched 4608 CDC timestamp rows, 2304 continuous rows exactly +1 rank clock; continuous join timestamps unchanged")
if __name__=="__main__":main()
