#!/usr/bin/env python3
"""Independent unbounded-integer oracle for the six-stage signed scorer."""
import argparse
import hashlib
import json
from pathlib import Path
import random

WIDTHS=(8,16,32,64)
COUNT=4096


def score(values,width):
    lo,hi=-(1<<(width-1)),(1<<(width-1))-1
    gross,fees,qty,pos,age,lat,wg,wf,wq,wp,wa,wl=values
    flags={}
    def clamp(name,v):
        flags[name]=-1 if v<lo else 1 if v>hi else 0
        return max(lo,min(hi,v))
    # MIN absolute clamps to MAX but is NOT itself an arithmetic saturation.
    absolute=min(abs(pos),hi)
    gross_term=clamp("gross_mul",gross*wg)
    fee_term=clamp("fee_mul",fees*wf)
    liquidity=clamp("liquidity_mul",qty*wq)
    exposure=clamp("exposure_mul",absolute*qty)
    result=clamp("fee_sub",gross_term-fee_term)
    result=clamp("liquidity_add",result+liquidity)
    inventory=clamp("inventory_mul",exposure*wp)
    result=clamp("inventory_sub",result-inventory)
    age_term=clamp("age_mul",age*wa)
    latency_term=clamp("latency_mul",lat*wl)
    result=clamp("age_sub",result-age_term)
    result=clamp("latency_sub",result-latency_term)
    return result,int(any(flags.values())),flags


def vectors(width):
    lo,hi=-(1<<(width-1)),(1<<(width-1))-1
    edges=[lo,lo+1,lo+2,-3,-2,-1,0,1,2,3,hi-2,hi-1,hi]
    # Target every product (including exposure and negative weight/quantity).
    directed=[[0]*12]
    for a,b in ((lo,-1),(lo,1),(hi,1),(hi,2),(lo,2),(1,-1),(0,lo),(hi,hi),(lo,lo),(lo+1,-1)):
        for x,y in ((0,6),(1,7),(2,8),(4,10),(5,11)):
            v=[0]*12;v[x]=a;v[y]=b;directed.append(v)
        for wp in (0,1,-1,hi,lo):
            v=[0]*12;v[3]=a;v[2]=b;v[9]=wp;directed.append(v)
    # Explicit intermediate overflow followed by cancellation, plus exact MIN/MAX.
    directed.extend([[hi,lo,0,0,0,0,1,1,0,0,0,0],
                     [lo,hi,0,0,0,0,1,1,0,0,0,0],
                     [hi,0,1,0,0,0,1,0,1,0,0,0],
                     [lo,0,1,0,0,0,1,0,-1,0,0,0],
                     [hi,0,1,1,0,0,1,0,0,-1,0,0],
                     [lo,0,1,1,0,0,1,0,0,1,0,0],
                     [hi,0,0,0,1,0,1,0,0,0,-1,0],
                     [lo,0,0,0,1,0,1,0,0,0,1,0],
                     [hi,0,0,0,0,1,1,0,0,0,0,-1],
                     [lo,0,0,0,0,1,1,0,0,0,0,1],
                     [1,0,1,lo,0,0,1,0,0,0,0,0],
                     [0,0,1,lo,0,0,0,0,0,1,0,0]])
    yield from directed
    rng=random.Random(0x14C0FFEE+width)
    for i in range(len(directed),COUNT):
        if i%4==0:yield [rng.randint(lo,hi) for _ in range(12)]
        elif i%4==1:yield [rng.choice(edges) for _ in range(12)]
        elif i%4==2:yield [rng.randint(-min(7,hi),min(7,hi)) for _ in range(12)]
        else:yield [rng.choice(edges) if rng.randrange(2) else rng.randint(-min(3,hi),min(3,hi)) for _ in range(12)]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir",type=Path,required=True)
    parser.add_argument("--report",type=Path,required=True)
    parser.add_argument("--include-odd",action="store_true")
    args=parser.parse_args();args.output_dir.mkdir(parents=True,exist_ok=True)
    cases=[]
    widths=(*WIDTHS,9,17,33) if args.include_odd else WIDTHS
    for width in widths:
        file=args.output_dir/f"score_w{width}.txt";mask=(1<<width)-1
        coverage={};sat_count=0;min_abs=0;min_abs_no_sat=0;total=0
        def word(x):return f"{x&mask:0{(width+3)//4}x}"
        with file.open("w",encoding="utf-8") as stream:
            for i,v in enumerate(vectors(width)):
                assert all(-(1<<(width-1))<=x<1<<(width-1) for x in v)
                result,sat,flags=score(v,width);sat_count+=sat;total+=1
                if v[3]==-(1<<(width-1)):
                    min_abs+=1;min_abs_no_sat+=not sat
                for name,flag in flags.items():
                    counts=coverage.setdefault(name,{"negative":0,"fit":0,"positive":0})
                    counts[{0:"fit",-1:"negative",1:"positive"}[flag]]+=1
                stream.write(" ".join([*(word(x) for x in v),word(result),str(sat),f"{i:04x}",f"{(i^0x5555):04x}",f"{(i^0xaaaa):04x}"])+"\n")
        assert total==COUNT and min_abs_no_sat and sat_count and sat_count<COUNT
        assert all(all(n>0 for n in counts.values()) for counts in coverage.values()),(width,coverage)
        cases.append({"width":width,"vectors":total,"saturated_vectors":sat_count,"min_position_vectors":min_abs,
                      "min_position_without_arithmetic_saturation":min_abs_no_sat,"operation_coverage":coverage,
                      "sha256":hashlib.sha256(file.read_bytes()).hexdigest()})
        print(f"PASS independent oracle width={width} vectors={total} saturated={sat_count} min-position-clamp-no-flag={min_abs_no_sat}")
    args.report.write_text(json.dumps({"schema":"score-optimization-vectors-v1","cases":cases,"total_vectors":COUNT*len(widths)},indent=2)+"\n")


if __name__=="__main__":
    main()
