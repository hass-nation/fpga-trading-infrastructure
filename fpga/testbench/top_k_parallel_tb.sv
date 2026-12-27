`timescale 1ns/1ps
// Read every slot after each transaction, including invalid slots and
// out-of-range indices, and compare reference where K>=2.
module top_k_parallel_tb;
 parameter integer W=32,I=96,K=4,CHUNK=16;
 localparam integer N=2048,IDX=K<=1?1:$clog2(K),CW=$clog2(K+1),P=3*W+3*I;
 logic clock=0,reset_n=1,clear=0,candidate_valid=0;
 always #(K+3) clock=~clock;
 logic signed [W-1:0] candidate_score,candidate_net_profit,candidate_quantity;
 logic [I-1:0] candidate_instrument,candidate_buy_venue,candidate_sell_venue;
 logic [IDX-1:0] result_index;
 wire [1:0] ready,valid;
 wire [CW-1:0] count[0:1];
 wire [63:0] accepted[0:1],discarded[0:1];
 wire signed [W-1:0] score[0:1],net[0:1],qty[0:1];
 wire [I-1:0] instr[0:1],buy[0:1],sell[0:1];
 wire [P-1:0] payload[0:1];
 for(genvar j=0;j<2;j=j+1)begin : pack
  assign payload[j]={score[j],net[j],qty[j],buy[j],sell[j],instr[j]};
 end
 top_k_parallel #(.WIDTH(W),.ID_WIDTH(I),.K(K),.CHUNK(CHUNK)) dut(
  .clock,.reset_n,.clear,.candidate_valid,.candidate_ready(ready[0]),
  .candidate_score,.candidate_net_profit,.candidate_quantity,.candidate_instrument,.candidate_buy_venue,.candidate_sell_venue,
  .result_index,.result_count(count[0]),.result_valid(valid[0]),.result_score(score[0]),.result_net_profit(net[0]),.result_quantity(qty[0]),
  .result_instrument(instr[0]),.result_buy_venue(buy[0]),.result_sell_venue(sell[0]),.accepted_count(accepted[0]),.discarded_count(discarded[0]));
 if(K>=2)begin : reference
  top_k_selector #(.WIDTH(W),.ID_WIDTH(I),.K(K)) ref_dut(
   .clock,.reset_n,.clear,.candidate_valid,.candidate_ready(ready[1]),
   .candidate_score,.candidate_net_profit,.candidate_quantity,.candidate_instrument,.candidate_buy_venue,.candidate_sell_venue,
   .result_index,.result_count(count[1]),.result_valid(valid[1]),.result_score(score[1]),.result_net_profit(net[1]),.result_quantity(qty[1]),
   .result_instrument(instr[1]),.result_buy_venue(buy[1]),.result_sell_venue(sell[1]),.accepted_count(accepted[1]),.discarded_count(discarded[1]));
 end
 logic [P-1:0] expected[0:K-1];
 logic [W-1:0] s,n,q;
 logic [I-1:0] b,v,id;
 integer fd,rc,cycle,j,exp_count,rs,cl,iv,inputs=0,slot_checks=0;
 logic [63:0] exp_accepted,exp_discarded;
 string filename;
 initial begin
  if(!$value$plusargs("vectors=%s",filename))$fatal(1,"missing vectors");
  fd=$fopen(filename,"r");if(!fd)$fatal(1,"cannot open vectors");
  for(cycle=0;cycle<N;cycle=cycle+1)begin
   @(negedge clock);
   rc=$fscanf(fd,"%d %d %d %h %h %h %h %h %h %d %d %d",rs,cl,iv,candidate_score,candidate_net_profit,candidate_quantity,
     candidate_buy_venue,candidate_sell_venue,candidate_instrument,exp_count,exp_accepted,exp_discarded);
   if(rc!=12)$fatal(1,"bad vector header cycle %0d",cycle);
   for(j=0;j<K;j=j+1)begin
    rc=$fscanf(fd,"%h %h %h %h %h %h",s,n,q,b,v,id);
    if(rc!=6)$fatal(1,"bad slot vector");
    expected[j]={s,n,q,b,v,id};
   end
   reset_n=rs!=0;clear=cl!=0;candidate_valid=iv!=0;
   if(reset_n&&candidate_valid&&!clear)inputs+=1;
   @(posedge clock);#1;
   if(!ready[0]||count[0]!==CW'(exp_count)||accepted[0]!==exp_accepted||discarded[0]!==exp_discarded)$fatal(1,"oracle counters cycle %0d",cycle);
   if(K>=2&&(ready[1]!==ready[0]||count[1]!==count[0]||accepted[1]!==accepted[0]||discarded[1]!==discarded[0]))$fatal(1,"reference counters cycle %0d",cycle);
   for(j=0;j<(1<<IDX);j=j+1)begin
    result_index=IDX'(j);#1;
    if(valid[0]!== (j<exp_count))$fatal(1,"slot validity cycle=%0d index=%0d",cycle,j);
    if(j<K)begin
     if(payload[0]!==expected[j])$fatal(1,"slot payload cycle=%0d rank=%0d actual=%h expected=%h",cycle,j,payload[0],expected[j]);
    end else if(payload[0]!=='0)$fatal(1,"invalid index nonzero");
    if(K>=2&&(valid[1]!==valid[0]||payload[1]!==payload[0]))$fatal(1,"ref payload cycle=%0d rank=%0d",cycle,j);
    slot_checks+=1;
   end
  end
  rc=$fscanf(fd,"%d",rs);if(rc==1)$fatal(1,"extra rows");$fclose(fd);
  $display("PASS parallel topK W=%0d I=%0d K=%0d chunk=%0d cycles=%0d inputs=%0d slot_checks=%0d",W,I,K,CHUNK,N,inputs,slot_checks);
  $finish;
 end
 initial begin #5000000;$fatal(1,"topK timeout");end
endmodule
