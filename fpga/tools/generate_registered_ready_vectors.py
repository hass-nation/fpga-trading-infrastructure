#!/usr/bin/env python3
"""Independent deque oracle for the two-entry registered-ready FIFO."""
import argparse
from collections import deque
import hashlib
import json
from pathlib import Path
import random

WIDTHS=(1,8,32,385)
CYCLES=4096

def generate(width,path):
    rng=random.Random(0x17F1F0+width)
    fifo=deque();counts={key:0 for key in ("push","pop","both","blocked_input","blocked_output","full_pop","full_reset","resets","steady_cycles")}
    # Fill/reset full; fill/pop from full even with input asserted; then
    # sustained streaming after reset. All other cycles use arbitrary offers.
    fixtures=[(0,0,0),(1,1,0),(1,1,0),(0,1,1),
              (1,1,0),(1,1,0),(1,1,1),(1,1,1),(0,0,0)]
    with path.open("w") as f:
        for cycle in range(CYCLES):
            if cycle<len(fixtures):reset,valid,ready=fixtures[cycle]
            elif cycle<len(fixtures)+128:reset,valid,ready=1,1,1
            else:reset,valid,ready=int(cycle%127!=0),rng.randrange(2),rng.randrange(2)
            data=rng.getrandbits(width)
            if not reset:
                counts["full_reset"]+=len(fifo)==2
                counts["resets"]+=1;fifo.clear()
            n=len(fifo);in_ready=int(n<2);out_valid=int(n>0);out_data=fifo[0] if n else 0
            push=bool(reset and valid and in_ready);pop=bool(reset and ready and out_valid)
            if reset:
                counts["push"]+=push;counts["pop"]+=pop;counts["both"]+=push and pop
                counts["blocked_input"]+=bool(valid and not in_ready)
                counts["blocked_output"]+=bool(out_valid and not ready)
                counts["full_pop"]+=bool(n==2 and pop)
                if len(fixtures)<cycle<len(fixtures)+128:
                    assert push and pop
                    counts["steady_cycles"]+=1
            if pop:fifo.popleft()
            if push:fifo.append(data)
            f.write(f"{reset} {valid} {ready} {data:x} {n} {in_ready} {out_valid} {out_data:x} {len(fifo)}\n")
    assert all(counts.values()) and counts["steady_cycles"]==127
    return {"width":width,"cycles":CYCLES,"coverage":counts,"sha256":hashlib.sha256(path.read_bytes()).hexdigest()}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--output-dir",required=True,type=Path);p.add_argument("--report",required=True,type=Path);a=p.parse_args()
    a.output_dir.mkdir(parents=True,exist_ok=True);cases=[]
    for width in WIDTHS:
        r=generate(width,a.output_dir/f"registered_ready_w{width}.txt");cases.append(r)
        print(f"PASS deque oracle width={width} cycles={CYCLES} pushes={r['coverage']['push']} pops={r['coverage']['pop']} full_pop={r['coverage']['full_pop']}")
    a.report.write_text(json.dumps({"schema":"registered-ready-deque-oracle-v1","cases":cases,"total_cycles":CYCLES*len(cases)},indent=2)+"\n")
if __name__=="__main__":main()
