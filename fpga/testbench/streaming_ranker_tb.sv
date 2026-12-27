`timescale 1ns/1ps
module streaming_ranker_tb;
 parameter integer PARALLEL_TOPK=0;
 localparam W=32,K=4;
 logic clock=0,reset_n=0;always #5 clock=~clock;
 logic batch_valid=0,batch_ready;logic[63:0]batch_first_sequence;
 logic byte_valid=0,byte_ready;logic[7:0]byte_data;
 logic descriptor_valid=0,descriptor_ready,descriptor_last,descriptor_eligible;
 logic[63:0]descriptor_sequence;
 logic signed[W-1:0]gross_profit,fees,quantity,position,quote_age,execution_latency;
 logic signed[W-1:0]gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight;
 logic[31:0]buy_venue,sell_venue;
 logic rank_enable=0,result_valid,result_ready=0,result_has_candidate,result_last,result_error;
 logic[63:0]result_sequence;logic[31:0]result_instrument,result_buy_venue,result_sell_venue;
 logic signed[W-1:0]result_score,result_net_profit,result_quantity;
 logic[63:0]frame_count,candidate_count,ranked_count,saturated_count,input_stall_cycles,result_stall_cycles;
 streaming_opportunity_ranker #(.WIDTH(W),.K(K),.PARALLEL_TOPK(PARALLEL_TOPK)) dut(.*);
 integer cycles=0,rank_stalls=0,descriptor_stalls=0;
 logic[31:0] random_state=32'hd091b32c;
 always @(negedge clock) begin
  // Long deterministic ranking stalls exercise a completely full score pipe.
  rank_enable=(cycles%1200>=1000);
 end
 always @(posedge clock) if(reset_n)begin
  cycles<=cycles+1;
  if(dut.core.score_out_valid&&!dut.core.score_out_ready)rank_stalls<=rank_stalls+1;
  if(descriptor_valid&&!descriptor_ready)descriptor_stalls<=descriptor_stalls+1;
 end
 function automatic [31:0] next_rng(input[31:0] x);
  reg[31:0] y;begin y=x^(x<<13);y=y^(y>>17);next_rng=y^(y<<5);end
 endfunction
 task automatic wait_random;
  begin random_state=next_rng(random_state);repeat(random_state%4)@(negedge clock);end
 endtask
 task automatic start_batch(input[63:0] first);
  begin
   @(negedge clock);batch_first_sequence=first;batch_valid=1;
   do @(posedge clock);while(!batch_ready);
   @(negedge clock);batch_valid=0;
  end
 endtask
 task automatic send_frame(input[303:0] wire_data);
  integer j;
  begin
   for(j=0;j<38;j=j+1)begin
    wait_random();byte_data=wire_data[j*8+:8];byte_valid=1;
    do @(posedge clock);while(!byte_ready);
    @(negedge clock);byte_valid=0;
   end
   // No following frame may be accepted until its descriptor is joined.
   repeat(3)begin
    @(negedge clock);if(byte_ready!==0)$fatal(1,"decoder failed to hold frame");
   end
   descriptor_valid=1;
   do @(posedge clock);while(!descriptor_ready);
   @(negedge clock);descriptor_valid=0;
  end
 endtask
 integer f,batches,b,n,frames,err,num,candidates,sats,rc,j,eligible;
 reg[303:0] wire_data;
 reg[63:0] first,ex_seq;
 reg[31:0]ex_i,ex_b,ex_v,ex_s,ex_n,ex_q;
 reg[260:0] held;
 integer batch_start, total_frames=0,total_candidates=0;
 string vectors;
 initial begin
  if(!$value$plusargs("vectors=%s",vectors))vectors="stream_vectors.txt";
  f=$fopen(vectors,"r");if(!f)$fatal(1,"cannot open vectors");
  rc=$fscanf(f,"%d",batches);if(rc!=1)$fatal(1,"invalid vector file");
  repeat(3)@(negedge clock);reset_n=1;
  // Reset after an incomplete frame must discard all byte state.
  start_batch(99);
  byte_data=99;byte_valid=1;@(posedge clock);@(negedge clock);byte_valid=0;
  reset_n=0;repeat(2)@(negedge clock);reset_n=1;
  for(b=0;b<batches;b=b+1)begin
   rc=$fscanf(f,"%d %d %d %d %d %h",frames,err,num,candidates,sats,first);
   if(rc!=6)$fatal(1,"batch header %0d",b);
   batch_start=cycles;start_batch(first);
   for(n=0;n<frames;n=n+1)begin
    rc=$fscanf(f,"%h %h %d %h %h %h %h %h %h %h %h %h %h %h %h %h %h",
      wire_data,descriptor_sequence,eligible,buy_venue,sell_venue,
      gross_profit,fees,quantity,position,quote_age,execution_latency,
      gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight);
    if(rc!=17)$fatal(1,"bad frame vector %0d/%0d",b,n);
    descriptor_eligible=eligible!=0;descriptor_last=n==frames-1;
    send_frame(wire_data);
   end
   wait(result_valid);@(negedge clock);
   if(frame_count!==64'(frames)||candidate_count!==64'(candidates)||ranked_count!==64'(candidates)||saturated_count!==64'(sats))
    $fatal(1,"counts batch %0d frame=%0d candidate=%0d ranked=%0d sat=%0d",b,frame_count,candidate_count,ranked_count,saturated_count);
   for(j=0;j<(num==0?1:num);j=j+1)begin
    if(num!=0)begin
     rc=$fscanf(f,"%h %h %h %h %h %h %h",ex_seq,ex_i,ex_b,ex_v,ex_s,ex_n,ex_q);
     if(rc!=7)$fatal(1,"invalid rank vector");
    end
    if(!result_valid||result_error!==(err!=0)||result_has_candidate!==(num!=0)||result_last!==(num==0||j==num-1))
     $fatal(1,"result flags batch=%0d rank=%0d",b,j);
    if(num!=0&&(result_sequence!==ex_seq||result_instrument!==ex_i||result_buy_venue!==ex_b||
      result_sell_venue!==ex_v||result_score!==ex_s||result_net_profit!==ex_n||result_quantity!==ex_q))
     $fatal(1,"result mismatch batch=%0d rank=%0d seq=%h score=%h expected=%h",b,j,result_sequence,result_score,ex_s);
    if(num==0&&{result_sequence,result_instrument,result_buy_venue,result_sell_venue,result_score,result_net_profit,result_quantity}!==256'b0)
     $fatal(1,"error or empty result leaked data");
    held={result_valid,result_has_candidate,result_last,result_error,result_sequence,result_instrument,
      result_buy_venue,result_sell_venue,result_score,result_net_profit,result_quantity,1'b0};
    repeat(4)begin
     @(posedge clock);#1;
     if({result_valid,result_has_candidate,result_last,result_error,result_sequence,result_instrument,
       result_buy_venue,result_sell_venue,result_score,result_net_profit,result_quantity,1'b0}!==held||
       byte_ready||batch_ready||descriptor_ready)$fatal(1,"stalled result changed");
    end
    @(negedge clock);result_ready=1;@(posedge clock);@(negedge clock);result_ready=0;
   end
   if(!batch_ready)$fatal(1,"batch completion");
   total_frames+=frames;total_candidates+=candidates;
   $display("batch=%0d frames=%0d candidates=%0d cycles=%0d error=%0d",b,frames,candidates,cycles-batch_start,err);
  end
  if(rank_stalls==0||descriptor_stalls==0)$fatal(1,"stall coverage missing");
  $display("PASS streaming batches=%0d frames=%0d candidates=%0d cycles=%0d rank_stalls=%0d descriptor_stalls=%0d",batches,total_frames,total_candidates,cycles,rank_stalls,descriptor_stalls);
  $fclose(f);$finish;
 end
 initial begin #20000000;$fatal(1,"timeout");end
endmodule
