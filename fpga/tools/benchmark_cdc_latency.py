#!/usr/bin/env python3
"""Reproducible digital-latency matrix; verifies raw samples before aggregating."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import subprocess
import tempfile

from synthesize_cdc_ranker import SOURCES

ROOT = Path(__file__).resolve().parents[2]
TB = "fpga/testbench/cdc_latency_tb.sv"
DEPTHS = (2, 8, 16)
RX_PERIODS = (25000, 50000, 100000)  # ps: 40, 20, 10 MHz
RANK_PERIOD = 50000
PROFILES = (0, 1)
N = 256


def distribution(values):
    ordered = sorted(values)
    if not ordered or ordered[0] <= 0:
        raise ValueError("non-positive or missing latency")
    return {"min_ps": ordered[0], "p50_ps": ordered[math.ceil(len(ordered)*0.50)-1],
            "p95_ps": ordered[math.ceil(len(ordered)*0.95)-1],
            "p99_ps": ordered[math.ceil(len(ordered)*0.99)-1], "max_ps": ordered[-1]}


def parse_case(log, depth, rx_period, profile):
    rows = [line.split() for line in log.splitlines() if line.startswith(("CASE ", "SAMPLE ", "SUMMARY "))]
    expected = [depth, rx_period, RANK_PERIOD, profile, N]
    if not rows or rows[0][0] != "CASE" or list(map(int, rows[0][1:])) != expected:
        raise ValueError("wrong case header")
    if len(rows) != N+2 or rows[-1][0] != "SUMMARY" or log.count("PASS latency benchmark") != 1:
        raise ValueError("missing or duplicate samples/summary/PASS")
    samples = []
    previous = (0, 0, 0, 0)
    for seq, row in enumerate(rows[1:-1], 1):
        if row[0] != "SAMPLE" or len(row) != 6:
            raise ValueError("malformed sample")
        i, sop, end, join, rank = map(int, row[1:])
        stamps = (sop, end, join, rank)
        if i != seq or not 0 < sop < end < join < rank or any(a <= b for a,b in zip(stamps,previous)):
            raise ValueError("invalid ordering/timestamps")
        if end-sop < 4*rx_period or (end-sop)%rx_period or (rank-join)%RANK_PERIOD:
            raise ValueError("impossible local-clock timing")
        previous = stamps
        samples.append((i,*stamps))
    if len(rows[-1]) != 11:
        raise ValueError("malformed summary")
    batch,first,last,words,rx_stalls,desc_stalls,rank_stalls,frame_stalls,result_stalls,peak = map(int,rows[-1][1:])
    if not 0 < batch < samples[0][1] < samples[-1][4] < first < last or words != 5*N:
        raise ValueError("invalid batch span/count")
    if not all(x >= 0 for x in (rx_stalls,desc_stalls,rank_stalls,frame_stalls,result_stalls)) or not 1 <= peak <= 4:
        raise ValueError("invalid telemetry")
    if profile == 0 and (rank_stalls or result_stalls):
        raise ValueError("unstalled profile stalled at controllable sink")
    if profile == 1 and (not rank_stalls or (rx_period <= RANK_PERIOD and not rx_stalls)):
        raise ValueError("stress coverage missing")
    # Steady cadence: N-1 intervals between the first and last accepted join.
    # Full batch rate includes start, ingress, candidate drain and all results.
    ideal = 1e12/(5*max(rx_period,RANK_PERIOD))
    steady = (N-1)*1e12/(samples[-1][3]-samples[0][3])
    batch_rate = N*1e12/(last-batch)
    if steady > 1.05*ideal or batch_rate > ideal:
        raise ValueError("unphysical rate relative to offered word service")
    report = {"cdc_depth":depth,"rx_period_ps":rx_period,"rank_period_ps":RANK_PERIOD,
              "profile":"stressed" if profile else "continuous","frames":N,
              "ideal_word_limited_frames_per_s":ideal,"join_frames_per_s":steady,
              "batch_frames_per_s":batch_rate,"join_efficiency":steady/ideal,
              "batch_duration_ps":last-batch,"first_result_latency_ps":first-batch,
              "rx_word_stall_cycles":rx_stalls,"descriptor_wait_cycles":desc_stalls,
              "rank_stall_cycles":rank_stalls,"frame_stall_cycles":frame_stalls,
              "result_stall_cycles":result_stalls,"metadata_fifo_peak":peak,
              "latency": {
                  "wire_sop_to_last":distribution([end-sop for _,sop,end,join,rank in samples]),
                  "last_rx_to_join":distribution([join-end for _,sop,end,join,rank in samples]),
                  "join_to_rank":distribution([rank-join for _,sop,end,join,rank in samples]),
                  "sop_to_rank":distribution([rank-sop for _,sop,end,join,rank in samples])}}
    return report,samples


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",required=True,type=Path)
    parser.add_argument("--samples",required=True,type=Path)
    parser.add_argument("--split-products",action="store_true")
    parser.add_argument("--parallel-topk",action="store_true")
    parser.add_argument("--registered-ready",action="store_true")
    args=parser.parse_args()
    all_sources=[*SOURCES,"fpga/rtl/top_k_parallel.sv","fpga/rtl/registered_rank_core.sv","fpga/rtl/registered_ready_fifo.sv",TB]
    sources=["fpga/rtl/top_k_parallel.sv" if p=="fpga/rtl/top_k_selector.sv" else p for p in SOURCES] if args.parallel_topk else SOURCES
    if args.registered_ready:
        sources=[q for p in sources for q in (["fpga/rtl/registered_ready_fifo.sv","fpga/rtl/registered_rank_core.sv"] if p=="fpga/rtl/opportunity_rank_core.sv" else [p])]
    defines=["-DFPGA_PARALLEL_TOPK"] if args.parallel_topk else []
    cases=[]
    with tempfile.TemporaryDirectory(prefix="cdc-bench-") as tmp, args.samples.open("w",newline="",encoding="utf-8") as f:
        writer=csv.writer(f,lineterminator="\n")
        writer.writerow(["cdc_depth","rx_period_ps","rank_period_ps","profile","sequence","sop_ps","last_rx_ps","join_ps","rank_ps"])
        for depth in DEPTHS:
            executable=Path(tmp)/"cdc_latency_tb"
            subprocess.run(["iverilog","-g2012","-Wall","-s","cdc_latency_tb",f"-Pcdc_latency_tb.CDC_DEPTH={depth}",f"-Pcdc_latency_tb.SPLIT_PRODUCTS={int(args.split_products)}",*defines,"-o",str(executable),*sources,TB],cwd=ROOT,check=True)
            for period in RX_PERIODS:
                for profile in PROFILES:
                    completed=subprocess.run(["vvp",str(executable),f"+rx_period={period}",f"+profile={profile}"],cwd=ROOT,text=True,capture_output=True,timeout=60)
                    if completed.returncode:
                        print(completed.stdout,completed.stderr,flush=True)
                        completed.check_returncode()
                    result,samples=parse_case(completed.stdout,depth,period,profile)
                    cases.append(result)
                    writer.writerows((depth,period,RANK_PERIOD,profile,*sample) for sample in samples)
                    print(f"PASS depth={depth} rx_period_ps={period} profile={profile} joins/s={result['join_frames_per_s']:.0f} p99_sop_rank_ps={result['latency']['sop_to_rank']['p99_ps']}",flush=True)
    if len(cases)!=18:
        raise RuntimeError("incomplete matrix")
    report={"schema":"cdc-latency-matrix-v1","measurement":"digital RTL simulation, picosecond timestamps",
            "split_products":args.split_products,"parallel_topk":args.parallel_topk,"registered_ready":args.registered_ready,"total_frames":sum(case["frames"] for case in cases),"cases":cases,
            "simulator":subprocess.check_output(["iverilog","-V"],text=True,stderr=subprocess.DEVNULL).splitlines()[0],
            "source_sha256":{p:hashlib.sha256((ROOT/p).read_bytes()).hexdigest() for p in all_sources},"compiled_sources":[*sources,TB],"defines":defines,
            "samples_sha256":hashlib.sha256(args.samples.read_bytes()).hexdigest(),
            "limits":["Ideal digital stimulus clocks, not measured device frequency or throughput.",
                      "Per-frame rank acceptance is internal, not an order transmission or batch result.",
                      "256 all-eligible synthetic frames per case; no market-profit claim."]}
    args.output.write_text(json.dumps(report,indent=2)+"\n")


if __name__=="__main__":
    main()
