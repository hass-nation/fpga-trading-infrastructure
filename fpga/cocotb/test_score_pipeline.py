from pathlib import Path
import cocotb
from cocotb.clock import Clock
from cocotb.triggers import FallingEdge, RisingEdge, Timer

MASK=(1<<64)-1
def signed(value):
    value=int(value)&MASK
    return value-(1<<64) if value&(1<<63) else value

def vectors():
    rows=[]
    for line in (Path(__file__).resolve().parents[2]/"score_vectors.txt").read_text().splitlines():
        fields=line.split()
        rows.append(([int(x,16) for x in fields[1:13]],signed(int(fields[13],16)),int(fields[14]),[int(x,16) for x in fields[15:18]]))
    assert len(rows)==512
    return rows

@cocotb.test()
async def cpu_rtl_differential(dut):
    cocotb.start_soon(Clock(dut.clock,10,unit="ns").start())
    dut.reset_n.value=0;dut.input_valid.value=0;dut.output_ready.value=0
    for _ in range(3):await RisingEdge(dut.clock)
    await FallingEdge(dut.clock);dut.reset_n.value=1

    # Accept a transaction, then asynchronously reset before it can emerge.
    await FallingEdge(dut.clock)
    for name,value in zip(("gross_profit","fees","quantity","position","quote_age","execution_latency","gross_weight","fee_weight","liquidity_weight","inventory_weight","age_weight","latency_weight"),(123,1,1,0,0,0,1,0,0,0,0,0)):getattr(dut,name).value=value
    dut.instrument_id.value=0xdead;dut.buy_venue_id.value=1;dut.sell_venue_id.value=2;dut.input_valid.value=1
    await RisingEdge(dut.clock);assert int(dut.input_ready.value)==1
    dut.reset_n.value=0;dut.input_valid.value=0;await Timer(1,unit="ns");assert int(dut.output_valid.value)==0
    await FallingEdge(dut.clock);dut.reset_n.value=1

    data=vectors();received=0;lfsr=0x1badf00d;done=False
    async def sink():
        nonlocal received,lfsr,done
        while not done:
            await FallingEdge(dut.clock)
            lfsr=((lfsr<<1)&0xffffffff)|(((lfsr>>31)^(lfsr>>21)^(lfsr>>1)^lfsr)&1)
            dut.output_ready.value=int((lfsr&7)!=0)
            await RisingEdge(dut.clock)
            if int(dut.output_valid.value) and int(dut.output_ready.value):
                values,expected,sat,ids=data[received]
                assert signed(dut.score.value)==expected
                assert int(dut.saturated.value)==sat
                assert signed(dut.output_gross_profit.value)==signed(values[0])
                assert signed(dut.output_fees.value)==signed(values[1])
                assert signed(dut.output_quantity.value)==signed(values[2])
                assert [int(dut.output_instrument_id.value),int(dut.output_buy_venue_id.value),int(dut.output_sell_venue_id.value)]==ids
                received+=1
    sink_task=cocotb.start_soon(sink())
    names=("gross_profit","fees","quantity","position","quote_age","execution_latency","gross_weight","fee_weight","liquidity_weight","inventory_weight","age_weight","latency_weight")
    for values,_,_,ids in data:
        await FallingEdge(dut.clock)
        for name,value in zip(names,values):getattr(dut,name).value=value
        dut.instrument_id.value=ids[0];dut.buy_venue_id.value=ids[1];dut.sell_venue_id.value=ids[2];dut.input_valid.value=1
        while True:
            await RisingEdge(dut.clock)
            if int(dut.input_ready.value):break
        await FallingEdge(dut.clock);dut.input_valid.value=0
    for _ in range(4096):
        if received==len(data):break
        await RisingEdge(dut.clock)
    assert received==len(data)
    await Timer(1,unit="ns");done=True;sink_task.cancel()
    assert int(dut.accepted_count.value)==len(data)
    assert int(dut.emitted_count.value)==len(data)
    assert int(dut.stall_cycle_count.value)>0
