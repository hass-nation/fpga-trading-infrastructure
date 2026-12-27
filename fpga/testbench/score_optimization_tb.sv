`timescale 1ns/1ps
// Same stimulus, clock and ready/valid schedule; both arithmetic modes must
// match the independent arbitrary-precision oracle and each other's cycles.
module score_optimization_tb;
 parameter integer W=32;
 localparam integer N=4096,ID=16;
 logic clock=0,reset_n=1,input_valid=0,output_ready=0;
 always #5 clock=~clock;
 logic signed [W-1:0] gross_profit,fees,quantity,position,quote_age,execution_latency,
  gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight;
 logic [ID-1:0] instrument_id,buy_venue_id,sell_venue_id;
 wire [1:0] input_ready,output_valid,saturated;
 wire signed [W-1:0] score[0:1],out_gross[0:1],out_fees[0:1],out_qty[0:1];
 wire [ID-1:0] out_id[0:1],out_buy[0:1],out_sell[0:1];
 wire [63:0] cycles[0:1],accepted[0:1],emitted[0:1],stalls[0:1],saturations[0:1];
 for(genvar mode=0;mode<2;mode=mode+1)begin : variants
  pipelined_saturating_score #(.WIDTH(W),.ID_WIDTH(ID),.OPTIMIZED(mode)) dut(
   .clock,.reset_n,.input_valid,.input_ready(input_ready[mode]),.output_ready,.output_valid(output_valid[mode]),
   .gross_profit,.fees,.quantity,.position,.quote_age,.execution_latency,
   .gross_weight,.fee_weight,.liquidity_weight,.inventory_weight,.age_weight,.latency_weight,
   .instrument_id,.buy_venue_id,.sell_venue_id,.score(score[mode]),.saturated(saturated[mode]),
   .output_gross_profit(out_gross[mode]),.output_fees(out_fees[mode]),.output_quantity(out_qty[mode]),
   .output_instrument_id(out_id[mode]),.output_buy_venue_id(out_buy[mode]),.output_sell_venue_id(out_sell[mode]),
   .cycle_count(cycles[mode]),.accepted_count(accepted[mode]),.emitted_count(emitted[mode]),
   .stall_cycle_count(stalls[mode]),.saturation_count(saturations[mode]));
 end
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
 wire [P-1:0] payload[0:1];
 assign payload[0]={score[0],out_gross[0],out_fees[0],out_qty[0],out_id[0],out_buy[0],out_sell[0],saturated[0]};
 assign payload[1]={score[1],out_gross[1],out_fees[1],out_qty[1],out_id[1],out_buy[1],out_sell[1],saturated[1]};
 string filename;
 always @(negedge clock)if(running)begin
  // First 32 retire in a true no-stall stream. Long deterministic stalls
  // subsequently fill all six entries and exercise simultaneous pop/push.
  output_ready=(sent<48)||(ticks%59>=35);
 end
 always @(posedge clock)if(reset_n)begin
  if(input_ready[0]!==input_ready[1]||output_valid[0]!==output_valid[1]||
     cycles[0]!==cycles[1]||accepted[0]!==accepted[1]||emitted[0]!==emitted[1]||
     stalls[0]!==stalls[1]||saturations[0]!==saturations[1])$fatal(1,"cycle/telemetry mismatch");
  if(output_valid[1]&&payload[0]!==payload[1])$fatal(1,"reference/optimized payload mismatch");
  if(running)begin
   ticks=ticks+1;
   if(held_valid&&(!output_valid[1]||payload[1]!==held))$fatal(1,"stalled result changed");
   held_valid=output_valid[1]&&!output_ready;held=payload[1];
   if(held_valid)blocked=blocked+1;
   if(input_valid&&!input_ready[1])input_stalls=input_stalls+1;
   if(input_valid&&input_ready[1])begin
    if(sent>=N)$fatal(1,"extra acceptance");
    accepted_at[sent]=ticks;
    if(sent>0&&sent<32&&accepted_at[sent]!=accepted_at[sent-1]+1)$fatal(1,"source initiation interval");
    sent=sent+1;
   end
   if(output_valid[1]&&output_ready)begin
    if(received>=sent||score[1]!==expected[received]||saturated[1]!==expected_sat[received]||
     out_gross[1]!==expected_gross[received]||out_fees[1]!==expected_fees[received]||out_qty[1]!==expected_qty[received]||
     out_id[1]!==expected_id[received]||out_buy[1]!==expected_buy[received]||out_sell[1]!==expected_sell[received])
      $fatal(1,"integer oracle mismatch width=%0d vector=%0d score=%h expected=%h sat=%b expected=%b",W,received,score[1],expected[received],saturated[1],expected_sat[received]);
    if(received<32&&ticks-accepted_at[received]!=6)$fatal(1,"six-cycle latency violated");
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
  // Flush a completely full six-entry pipeline, with output stalled. Valid
  // must disappear asynchronously; no old result or counter can survive.
  #1;reset_n=0;repeat(3)@(negedge clock);reset_n=1;drive(1);input_valid=1;
  wait(!input_ready[1]);@(negedge clock);
  if(accepted[1]!=6||!output_valid[1]||input_ready[0])$fatal(1,"full reset fixture");
  #2;reset_n=0;input_valid=0;#1;
  if(output_valid!=2'b00||accepted[1]!=0||accepted[0]!=0||emitted[1]!=0)$fatal(1,"reset failed");
  repeat(3)@(negedge clock);reset_n=1;output_ready=1;running=1;
  for(step=0;step<N;step=step+1)begin
   // Drive on a falling edge and hold until accepted. No hidden bubbles in
   // the first 48 vectors; vary gaps later without mutating stalled data.
   if(step>=48&&step%13==0)begin input_valid=0;repeat(step%4+1)@(negedge clock);end
   drive(step);input_valid=1;
   do @(posedge clock);while(!input_ready[1]);
   @(negedge clock);
  end
  input_valid=0;wait(received==N);@(negedge clock);
  if(sent!=N||accepted[1]!=N||emitted[1]!=N||saturations[1]!=expected_sats||stalls[1]!=blocked||
     blocked==0||input_stalls==0||output_valid!=2'b00)$fatal(1,"final telemetry or stall coverage failed");
  $display("PASS optimized score width=%0d vectors=%0d saturations=%0d output_stalls=%0d input_stalls=%0d II=1 latency=6 full_reset=1",W,received,expected_sats,blocked,input_stalls);
  $finish;
 end
 initial begin #3000000;$fatal(1,"score optimization timeout");end
endmodule
