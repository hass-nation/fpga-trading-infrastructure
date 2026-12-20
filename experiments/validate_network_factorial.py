#!/usr/bin/env python3
import json,sys
def require(x,m):
 if not x:raise ValueError(m)
r=json.load(open(sys.argv[1],encoding="utf-8"));require(r["schema"]=="network-factorial-v1","bad schema");require(r["case_count"]==128 and len(r["cases_sha256"])==64,"bad case evidence")
levels={f:[x["level"]for x in r["effects"][f]]for f in r["dimensions"]};require(all(len(v)==2 for v in levels.values()),"factors are not two-level")
for factor,entries in r["effects"].items():
 require(all(e["cases"]==64 for e in entries),f"unbalanced {factor}")
 require(sum(e["quote_delivered"]for e in entries)==r["overall"]["quote_delivered"],f"bad {factor} totals")
low,high=r["effects"]["bandwidth_bps"];require(high["latency_ns"]["p99"]<low["latency_ns"]["p99"],"bandwidth did not reduce p99")
idle,loaded=r["effects"]["background_packets"];require(loaded["quote_drop_rate"]>=idle["quote_drop_rate"],"load did not increase loss")
fifo,priority=r["effects"]["queue"];require(priority["latency_ns"]["p99"]<fifo["latency_ns"]["p99"]and priority["opportunity_case_rate"]>fifo["opportunity_case_rate"],"priority queue did not protect quotes")
store,cut=sorted(r["effects"]["switching"],key=lambda x:x["level"],reverse=True);require(cut["latency_ns"]["p99"]<store["latency_ns"]["p99"],"cut-through did not reduce p99")
print("network factorial report validated")
