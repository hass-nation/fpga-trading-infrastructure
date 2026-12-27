#!/usr/bin/env python3
"""Independent stable-sort oracle after every reset, clear, bubble and input."""
import argparse
import hashlib
import json
from pathlib import Path
import random

CONFIGS=((8,8,2),(16,16,3),(32,96,4),(32,32,8),(64,96,16),(9,17,1))
CYCLES=2048

def key(row):
    score,net,qty,buy,sell,instrument=row
    return (-score,-net,-qty,buy,sell,instrument)

def commands(w,i,k):
    rng=random.Random(0x1600A+w*13+i*7+k)
    low,high=-(1<<(w-1)),(1<<(w-1))-1
    imax=(1<<i)-1
    zero=(0,0,0,0,0,0)
    # Independently force every comparison field to be the deciding one.
    yield 0,0,0,zero
    for field in range(6):
        center=[0,0,0,imax//2,imax//2,imax//2]
        yield 1,1,1,tuple(center)  # clear wins over simultaneous input
        worse=list(center);better=list(center)
        worse[field]=low if field<3 else imax
        better[field]=high if field<3 else 0
        for row in (tuple(center),tuple(worse),tuple(better),tuple(better),tuple(center)):
            yield 1,0,1,row
    # Full-capacity resets, descending and ascending sequences, exact ties.
    for reverse in (False,True):
        yield 1,1,0,zero
        for n in range(2*k+4):
            yield 1,0,1,((-(n-k) if reverse else n-k),0,0,0,0,n)
        yield 0,0,1,zero
    steps=1+6*6+2*(2*k+6)
    signed_edges=[low,low+1,-1,0,1,high-1,high]
    id_edges=[0,1,imax//2,imax-1,imax]
    for n in range(steps,CYCLES):
        # Tie-heavy, full range, and ID values straddling the signed boundary.
        mode=n%7
        if mode==0:
            row=tuple(rng.randint(low,high) for _ in range(3))+tuple(rng.randrange(imax+1) for _ in range(3))
        elif mode==1:
            row=tuple(rng.choice(signed_edges) for _ in range(3))+tuple(rng.choice(id_edges) for _ in range(3))
        elif mode==2:
            row=(0,0,0,imax,imax,rng.choice(id_edges))
        elif mode==3:
            row=(1,1,1,rng.choice(id_edges),rng.choice(id_edges),rng.choice(id_edges))
        else:
            row=(0,0,0,0,0,0)
        yield int(n%191!=0),int(n%89==0),int(n%11!=0),row

def generate(w,i,k,path):
    retained=[];accepted=discarded=0;covered=set();updates=0;full_inputs=0;clears=resets=bubbles=0
    def fmt(row):
        return [f"{x&((1<<(w if n<3 else i))-1):x}" for n,x in enumerate(row)]
    zero=(0,0,0,0,0,0)
    with path.open("w") as stream:
        for reset_n,clear,valid,row in commands(w,i,k):
            if not reset_n:retained=[];accepted=discarded=0;resets+=1
            elif clear:retained=[];accepted=discarded=0;clears+=1
            elif valid:
                updates+=1
                for old in retained:
                    covered.add(next((j for j in range(6) if row[j]!=old[j]),6))
                discarded+=len(retained)==k
                full_inputs+=len(retained)==k
                accepted+=1
                # Stable sorted history, independently implemented; strict ties
                # preserve earlier arrival. Never use the RTL insertion rule.
                retained=sorted([*retained,row],key=key)[:k]
            else:bubbles+=1
            stream.write(" ".join([str(reset_n),str(clear),str(valid),*fmt(row),str(len(retained)),str(accepted),str(discarded),
                                   *(word for old in retained+[zero]*(k-len(retained)) for word in fmt(old))])+"\n")
    assert len(path.read_text().splitlines())==CYCLES
    assert covered==set(range(7)) and full_inputs and clears and resets and bubbles
    return {"width":w,"id_width":i,"k":k,"cycles":CYCLES,"accepted_inputs":updates,"full_inputs":full_inputs,
            "clear_cycles":clears,"reset_cycles":resets,"bubbles":bubbles,"deciding_fields":sorted(covered),
            "sha256":hashlib.sha256(path.read_bytes()).hexdigest()}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--output-dir",type=Path,required=True);p.add_argument("--report",type=Path,required=True);a=p.parse_args()
    a.output_dir.mkdir(parents=True,exist_ok=True)
    cases=[]
    for w,i,k in CONFIGS:
        r=generate(w,i,k,a.output_dir/f"topk_w{w}_i{i}_k{k}.txt");cases.append(r)
        print(f"PASS sort oracle W={w} I={i} K={k}: {CYCLES} cycles, {r['accepted_inputs']} inputs, all six tie levels plus equality")
    a.report.write_text(json.dumps({"schema":"parallel-topk-oracle-v1","cases":cases,"total_cycles":sum(c["cycles"] for c in cases)},indent=2)+"\n")
if __name__=="__main__":main()
