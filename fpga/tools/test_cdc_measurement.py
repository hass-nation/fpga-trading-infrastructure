#!/usr/bin/env python3
"""Negative/positive tests for measurement validation; fixtures are not results."""
import copy
import unittest

from benchmark_cdc_latency import N, parse_case, distribution
from ecp5_cdc_place_route import gray_paths, sdf_interconnects, measure_paths


def fixture_log():
    # Synthetic unit-test input only, never written as measured output.
    lines=[f"CASE 8 25000 50000 0 {N}"]
    for i in range(1,N+1):
        sop=100000+(i-1)*250000
        lines.append(f"SAMPLE {i} {sop} {sop+100000} {sop+200000} {sop+500000}")
    final=100000+(N-1)*250000+500000
    lines.extend([f"SUMMARY 50000 {final+50000} {final+200000} {N*5} 0 1 0 0 0 1","PASS latency benchmark"])
    return "\n".join(lines)


def fixture_netlist():
    module={"ports":{"rx_clock":{"bits":[2]},"clock":{"bits":[3]}},"netnames":{},"cells":{}}
    bit=10
    for raw,a,b,source,dest in (("wgray","wgray_r1","wgray_r2",2,3),("rgray","rgray_w1","rgray_w2",3,2)):
        vectors=[]
        for stage in (raw,a,b):
            vectors.append(list(range(bit,bit+4)))
            module["netnames"]["dut.crossing."+stage]={"bits":vectors[-1]}
            bit+=4
        for j in range(4):
            for stage,output,inp,clk in ((raw,vectors[0][j],100+j,source),(a,vectors[1][j],vectors[0][j],dest),(b,vectors[2][j],vectors[1][j],dest)):
                module["cells"][f"{stage}_{j}"]={"type":"TRELLIS_FF","port_directions":{"Q":"output","DI":"input","CLK":"input"},"connections":{"Q":[output],"DI":[inp],"CLK":[clk]}}
    return module


class MeasurementTests(unittest.TestCase):
    def test_percentiles(self):
        self.assertEqual(distribution(list(range(1,101))),{"min_ps":1,"p50_ps":50,"p95_ps":95,"p99_ps":99,"max_ps":100})

    def test_fixture_valid(self):
        report,samples=parse_case(fixture_log(),8,25000,0)
        self.assertEqual(len(samples),N)
        self.assertEqual(report["join_frames_per_s"],4_000_000)
        self.assertEqual(report["latency"]["sop_to_rank"]["p99_ps"],500000)

    def test_missing_sample(self):
        with self.assertRaises(ValueError):
            parse_case(fixture_log().replace("SAMPLE 1 100000 200000 300000 600000\n",""),8,25000,0)

    def test_impossible_latency(self):
        with self.assertRaises(ValueError):
            parse_case(fixture_log().replace("SAMPLE 1 100000 200000 300000 600000","SAMPLE 1 100000 110000 300000 600000"),8,25000,0)

    def test_clock_and_sync_structure(self):
        module=fixture_netlist()
        self.assertEqual(sum(len(x["paths"]) for x in gray_paths(module)),8)
        incorrect=copy.deepcopy(module);incorrect["cells"]["wgray_r1_0"]["connections"]["CLK"]=[2]
        with self.assertRaises(ValueError): gray_paths(incorrect)
        incorrect=copy.deepcopy(module);incorrect["cells"]["wgray_r1_1"]["connections"]["DI"]=[10]
        with self.assertRaises(ValueError): gray_paths(incorrect)
        # A first-stage output must not feed more than the matching second stage.
        incorrect=copy.deepcopy(module);incorrect["cells"]["wgray_0"]["connections"]["DI"]=[14]
        with self.assertRaises(ValueError): gray_paths(incorrect)

    def test_sdf_paths_and_missing_endpoint(self):
        paths=gray_paths(fixture_netlist())
        sdf="(TIMESCALE 1ps)\n"+"\n".join(
            f"(INTERCONNECT {p['source']}/Q {p['stage1']}/DI (100:200:{300+10*p['bit']}) (200:300:400))\n"
            f"(INTERCONNECT {p['stage1']}/Q {p['stage2']}/DI (400:500:600) (100:200:300))"
            for bus in paths for p in bus["paths"])
        links=sdf_interconnects(sdf)
        result=measure_paths(paths,links)
        self.assertTrue(all(bus["route_only_budget_met"] for bus in result))
        self.assertEqual(result[0]["max_source_to_stage1_ns"],0.4)
        self.assertEqual(result[0]["max_stage1_to_stage2_ns"],0.6)
        with self.assertRaises(ValueError): measure_paths(paths,{})
        slow=links.copy();slow[("wgray_0/Q","wgray_r1_0/DI")]=26.0
        self.assertFalse(measure_paths(paths,slow)[0]["route_only_budget_met"])


if __name__=="__main__":
    unittest.main(verbosity=2)
