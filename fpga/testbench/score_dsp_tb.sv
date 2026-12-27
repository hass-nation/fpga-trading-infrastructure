`timescale 1ns/1ps
// Independent arbitrary-precision oracle, including full elastic stalls and reset.
module score_dsp_tb;
 parameter integer W=32;
 localparam integer N=4096,ID=16;
 logic clock=0,reset_n=1,input_valid=0,output_ready=0;
 always #5 clock=~clock;
 logic signed [W-1:0] gross_profit,fees,quantity,position,quote_age,execution_latency,
  gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight;
 logic [ID-1:0] instrument_id,buy_venue_id,sell_venue_id;
 wire input_ready,output_valid,saturated;
 wire signed [W-1:0] score,out_gross,out_fees,out_qty;
 wire [ID-1:0] out_id,out_buy,out_sell;
 wire [63:0] cycles,accepted,emitted,stalls,saturations;
 dsp_pipelined_saturating_score #(.WIDTH(W),.ID_WIDTH(ID)) dut(
   .clock,.reset_n,.input_valid,.input_ready(input_ready),.output_ready,.output_valid(output_valid),
   .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
   .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
   .instrument_id,.buy_venue_id,.sell_venue_id,.score(score),.saturated(saturated),
   .output_gross_profit(out_gross),.output_fees(out_fees),.output_quantity(out_qty),
   .output_instrument_id(out_id),.output_buy_venue_id(out_buy),.output_sell_venue_id(out_sell),
   .cycle_count(cycles),.accepted_count(accepted),.emitted_count(emitted),
   .stall_cycle_count(stalls),.saturation_count(saturations));
 logic signed [W-1:0] v0,v1,v2,v3,v4,v5,v6,v7,v8,v9,v10,v11,expected_value;
 logic [ID-1:0] vi,vb,vs;
 logic [12*W-1:0] values[0:N-1];
 logic signed [W-1:0] expected[0:N-1],expected_gross[0:N-1],expected_fees[0:N-1],expected_qty[0:N-1];
 logic expected_sat[0:N-1];logic [ID-1:0] expected_id[0:N-1],expected_buy[0:N-1],expected_sell[0:N-1];
 integer accepted_at[0:N-1];
 integer ticks=0,sent=0,received=0,blocked=0,expected_sats=0,input_stalls=0,step=0;
 integer f,rc,idx,sat_int;
 logic running=0,held_valid=0;
 localparam integer P=4*W+3*ID+1;
 logic [P-1:0] held;
 wire [P-1:0] payload;
 assign payload={score,out_gross,out_fees,out_qty,out_id,out_buy,out_sell,saturated};
 string filename;
 always @(negedge clock)if(running)begin
  // First 32 retire in a true no-stall stream. Long deterministic stalls
  // subsequently fill all twelve entries and exercise simultaneous pop/push.
  output_ready=(sent<48)||(ticks%59>=35);
 end
 always @(posedge clock)if(reset_n)begin
  if(running)begin
   if(accepted<emitted||accepted-emitted>12)$fatal(1,"elastic occupancy out of range");
   ticks=ticks+1;
   if(held_valid&&(!output_valid||payload!==held))$fatal(1,"stalled result changed");
   held_valid=output_valid&&!output_ready;held=payload;
   if(held_valid)blocked=blocked+1;
   if(input_valid&&!input_ready)input_stalls=input_stalls+1;
   if(input_valid&&input_ready)begin
    if(sent>=N)$fatal(1,"extra acceptance");
    accepted_at[sent]=ticks;
    if(sent>0&&sent<32&&accepted_at[sent]!=accepted_at[sent-1]+1)$fatal(1,"source initiation interval");
    sent=sent+1;
   end
   if(output_valid&&output_ready)begin
    if(received>=sent||score!==expected[received]||saturated!==expected_sat[received]||
     out_gross!==expected_gross[received]||out_fees!==expected_fees[received]||out_qty!==expected_qty[received]||
     out_id!==expected_id[received]||out_buy!==expected_buy[received]||out_sell!==expected_sell[received])
      $fatal(1,"integer oracle mismatch width=%0d vector=%0d score=%h expected=%h sat=%b expected=%b",W,received,score,expected[received],saturated,expected_sat[received]);
    if(received<32&&ticks-accepted_at[received]!=12)$fatal(1,"twelve-cycle latency violated");
    received=received+1;
   end
  end
 end
 task automatic drive(input integer i);
  begin
   {gross_profit,fees,quantity,position,quote_age,execution_latency,gross_weight,fee_weight,
    liquidity_weight,inventory_weight,age_weight,latency_weight}=values[i];
   instrument_id=expected_id[i];buy_venue_id=expected_buy[i];sell_venue_id=expected_sell[i];
  end
 endtask
 initial begin
  if(!$value$plusargs("vectors=%s",filename))$fatal(1,"missing vector filename");
  f=$fopen(filename,"r");if(!f)$fatal(1,"cannot open vectors");
  for(idx=0;idx<N;idx=idx+1)begin
   rc=$fscanf(f,"%h %h %h %h %h %h %h %h %h %h %h %h %h %d %h %h %h",v0,v1,v2,v3,v4,v5,v6,v7,v8,v9,v10,v11,expected_value,sat_int,vi,vb,vs);
   if(rc!=17||(sat_int!=0&&sat_int!=1))$fatal(1,"bad vector row %0d",idx);
   values[idx]={v0,v1,v2,v3,v4,v5,v6,v7,v8,v9,v10,v11};expected[idx]=expected_value;expected_sat[idx]=sat_int!=0;
   expected_gross[idx]=v0;expected_fees[idx]=v1;expected_qty[idx]=v2;expected_id[idx]=vi;expected_buy[idx]=vb;expected_sell[idx]=vs;
   expected_sats+=sat_int;
  end
  rc=$fscanf(f,"%h",v0);if(rc==1)$fatal(1,"extra vector rows");$fclose(f);
  // Flush a completely full twelve-entry pipeline, with output stalled. Valid
  // must disappear asynchronously; no old result or counter can survive.
  #1;reset_n=0;repeat(3)@(negedge clock);reset_n=1;drive(1);input_valid=1;
  wait(!input_ready);@(negedge clock);
  if(accepted!=12||!output_valid)$fatal(1,"full reset fixture");
  #2;reset_n=0;input_valid=0;#1;
  if(output_valid!=1'b0||accepted!=0||emitted!=0)$fatal(1,"reset failed");
  repeat(3)@(negedge clock);reset_n=1;output_ready=1;running=1;
  for(step=0;step<N;step=step+1)begin
   // Drive on a falling edge and hold until accepted. No hidden bubbles in
   // the first 48 vectors; vary gaps later without mutating stalled data.
   if(step>=48&&step%13==0)begin input_valid=0;repeat(step%4+1)@(negedge clock);end
   drive(step);input_valid=1;
   do @(posedge clock);while(!input_ready);
   @(negedge clock);
  end
  input_valid=0;wait(received==N);@(negedge clock);
  if(sent!=N||accepted!=N||emitted!=N||saturations!=expected_sats||stalls!=blocked||
     blocked==0||input_stalls==0||output_valid!=1'b0)$fatal(1,"final telemetry or stall coverage failed");
  $display("PASS split DSP score width=%0d vectors=%0d saturations=%0d output_stalls=%0d input_stalls=%0d II=1 latency=12 full_reset=1",W,received,expected_sats,blocked,input_stalls);
  $finish;
 end
 initial begin #3000000;$fatal(1,"score optimization timeout");end
endmodule
