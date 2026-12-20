`timescale 1ns/1ps
module pipelined_score_throughput_tb;
 localparam W=16,N=8;logic clock=0,reset_n=0,input_valid=0,input_ready,output_valid,output_ready=1,saturated;
 logic signed[W-1:0]gross=0,zero=0,one=1,score,out_gross,out_fees,out_quantity;logic[7:0]id=0,out_id,out_buy,out_sell;
 logic[63:0]cycles,accepted,emitted,stalls,saturations;integer sent=0,received=0,ticks=0,first_accept=-1,first_output=-1;
 always #5 clock=~clock;
 pipelined_saturating_score #(.WIDTH(W),.ID_WIDTH(8))dut(.clock,.reset_n,.input_valid,.input_ready,.gross_profit(gross),.fees(zero),.quantity(one),.position(zero),.quote_age(zero),.execution_latency(zero),.gross_weight(one),.fee_weight(zero),.liquidity_weight(zero),.inventory_weight(zero),.age_weight(zero),.latency_weight(zero),.instrument_id(id),.buy_venue_id(zero[7:0]),.sell_venue_id(one[7:0]),.output_valid,.output_ready,.score,.output_gross_profit(out_gross),.output_fees(out_fees),.output_quantity(out_quantity),.output_instrument_id(out_id),.output_buy_venue_id(out_buy),.output_sell_venue_id(out_sell),.saturated,.cycle_count(cycles),.accepted_count(accepted),.emitted_count(emitted),.stall_cycle_count(stalls),.saturation_count(saturations));
 always @(posedge clock)begin
  ticks=ticks+1;
  if(reset_n&&input_valid&&input_ready)begin if(first_accept<0)first_accept=ticks;sent=sent+1;end
  if(reset_n&&output_valid&&output_ready)begin if(first_output<0)first_output=ticks;if(score!==received+1||out_id!==received)$fatal(1,"pipeline ordering mismatch index=%0d score=%0d",received,score);received=received+1;end
 end
 integer n;
 initial begin
  repeat(3)@(negedge clock);reset_n=1;
  for(n=0;n<N;n=n+1)begin @(negedge clock);if(!input_ready)$fatal(1,"unexpected input stall");gross=n+1;id=n;input_valid=1;end
  @(negedge clock);input_valid=0;
  wait(received==N);@(negedge clock);
  if(sent!=N||accepted!=N||emitted!=N||first_output-first_accept!=6||stalls!=0||saturations!=0)$fatal(1,"throughput/latency mismatch accepted=%0d emitted=%0d latency=%0d",accepted,emitted,first_output-first_accept);
  $display("PASS pipelined scorer II=1 latency=6 vectors=%0d",received);$finish;
 end
 initial begin #5000;$fatal(1,"timeout");end
endmodule
