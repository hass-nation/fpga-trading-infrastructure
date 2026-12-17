import json,sys
documents=[]
for name in sys.argv[1:]:
    with open(name) as stream:data=json.load(stream)
    assert data["schema"]=="benchmark-v1" and data["sample_count"]==len(data["optimized"]["latency"]["samples"])
    for implementation in ("optimized","reference"):
        latency=data[implementation]["latency"]
        assert latency["unit"]=="ns" and latency["min"]<=latency["p50"]<=latency["p90"]<=latency["p99"]<=latency["max"]
    assert data["environment"]["clock"]=="steady_clock" and data["operations_per_sample"]>0
    documents.append(data)
json.dump({"schema":"benchmark-suite-v1","results":documents},sys.stdout,indent=2,sort_keys=True);print()
