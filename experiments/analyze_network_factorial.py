#!/usr/bin/env python3
import hashlib,json,sys

FACTORS=("spines","bandwidth_bps","buffer_bytes","background_packets","queue","switching","ecmp_seed")
def percentile(values,p):
 values=sorted(values);return values[max(0,(len(values)*p+99)//100-1)] if values else 0
def summary(cases,offered):
 latencies=[v for case in cases for v in case["quote_latency_ns"]];delivered=sum(c["quote_delivered"]for c in cases);opportunities=sum(c["opportunities"]for c in cases)
 return{"cases":len(cases),"quote_offered":len(cases)*offered,"quote_delivered":delivered,"quote_drop_rate":round(1-delivered/(len(cases)*offered),6),"latency_ns":{"p50":percentile(latencies,50),"p99":percentile(latencies,99),"samples":len(latencies)},"opportunity_case_rate":round(sum(c["opportunities"]>0 for c in cases)/len(cases),6),"mean_opportunities":round(opportunities/len(cases),6)}
raw=json.load(sys.stdin);cases=raw["cases"];offered=raw["quote_packets_per_case"]
effects={}
for factor in FACTORS:
 effects[factor]=[]
 for level in sorted({c[factor]for c in cases},key=str):
  effects[factor].append({"level":level,**summary([c for c in cases if c[factor]==level],offered)})
case_bytes=json.dumps(cases,sort_keys=True,separators=(",",":")).encode()
report={"schema":"network-factorial-v1","design":"full_factorial_2_level","dimensions":list(FACTORS),"case_count":len(cases),"cases_sha256":hashlib.sha256(case_bytes).hexdigest(),"quote_packets_per_case":offered,"overall":summary(cases,offered),"effects":effects,"limitations":["Factor summaries are marginal associations across this deterministic grid, not causal estimates from physical hardware.","Latency percentiles exclude dropped quotes; drop rate must be interpreted alongside latency to avoid survivorship bias.","Six quotes per case are aggregated across 128 cases and do not represent a production traffic distribution."]}
json.dump(report,sys.stdout,indent=2);print()
