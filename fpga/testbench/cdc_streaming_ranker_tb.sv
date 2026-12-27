`timescale 1ns/1ps
module cdc_streaming_ranker_tb;
 parameter integer SPLIT_PRODUCTS=0;
 parameter integer PARALLEL_TOPK=0;
 localparam W=32,K=4;
 logic clock=0,rx_clock=0,reset_n=1;always #5 clock=~clock;
 integer rx_half=3;
 initial begin if($value$plusargs("rx_half=%d",rx_half))begin end #1;forever #(rx_half)rx_clock=~rx_clock;end
 logic batch_valid=0,batch_ready;logic[63:0]batch_first_sequence;
 logic rx_valid=0,rx_ready,rx_sop,rx_last,rx_batch_last;logic[63:0]rx_data;logic[7:0]rx_keep;
 logic [63:0] orphan_words,recovered_packets;
 logic descriptor_valid=0,descriptor_ready,descriptor_last,descriptor_eligible;
 logic[63:0]descriptor_sequence;
 logic signed[W-1:0]gross_profit,fees,quantity,position,quote_age,execution_latency;
 logic signed[W-1:0]gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight;
 logic[31:0]buy_venue,sell_venue;
 logic rank_enable=0,result_valid,result_ready=0,result_has_candidate,result_last,result_error;
 logic[63:0]result_sequence;logic[31:0]result_instrument,result_buy_venue,result_sell_venue;
 logic signed[W-1:0]result_score,result_net_profit,result_quantity;
 logic[63:0]frame_count,candidate_count,ranked_count,saturated_count,input_stall_cycles,result_stall_cycles;
 logic[63:0]accepted_word_count,frame_stall_cycles;logic[2:0]fifo_level,fifo_high_water;
 cdc_streaming_opportunity_ranker #(.WIDTH(W),.K(K),.FIFO_DEPTH(4),.CDC_DEPTH(8),.SPLIT_PRODUCTS(SPLIT_PRODUCTS),.PARALLEL_TOPK(PARALLEL_TOPK)) dut(.*);
 integer cycles=0,rank_stalls=0,descriptor_stalls=0,word_stalls=0;
 integer b=0;logic stress=0;
 logic[31:0] random_state=32'hd091b32c;
 always @(negedge clock) begin
  // Long deterministic ranking stalls exercise a completely full score pipe.
  rank_enable=!stress||(cycles%180>=130);
 end
 always @(posedge clock) if(reset_n)begin
  cycles<=cycles+1;
  if(dut.ranker.core.score_out_valid&&!dut.ranker.core.score_out_ready)rank_stalls<=rank_stalls+1;
  if(descriptor_valid&&!descriptor_ready)descriptor_stalls<=descriptor_stalls+1;

 end
 always @(posedge rx_clock) if(reset_n&&rx_valid&&!rx_ready)word_stalls<=word_stalls+1;
 function automatic [31:0] next_rng(input[31:0] x);
  reg[31:0] y;begin y=x^(x<<13);y=y^(y>>17);next_rng=y^(y<<5);end
 endfunction
 task automatic wait_random;
  begin random_state=next_rng(random_state);repeat(random_state%4)@(negedge rx_clock);end
 endtask
 task automatic start_batch(input[63:0] first);
  begin
   @(negedge clock);batch_first_sequence=first;batch_valid=1;
   do @(posedge clock);while(!batch_ready);
   @(negedge clock);batch_valid=0;
  end
 endtask
 task automatic send_word(input[63:0] data,input[7:0] keep,input logic sop,last,batch_last);
  begin
   @(negedge rx_clock);rx_data=data;rx_keep=keep;rx_sop=sop;rx_last=last;rx_batch_last=batch_last;rx_valid=1;
   do @(posedge rx_clock);while(!rx_ready);
   @(negedge rx_clock);rx_valid=0;
  end
 endtask
 task automatic send_frame(input[303:0] data,input logic last);
  integer j;reg[319:0] padded;
  begin
   padded={16'b0,data};
   for(j=0;j<5;j=j+1)begin
    if(stress)wait_random();
    send_word(padded[j*64+:64],j==4?8'h3f:8'hff,j==0,j==4,j==4&&last);
   end
  end
 endtask
 task automatic descriptor(input[63:0] seq,input logic eligible,last,input[31:0] buy,sell,input[383:0] values);
  begin
   descriptor_sequence=seq;descriptor_eligible=eligible;descriptor_last=last;buy_venue=buy;sell_venue=sell;
   {gross_profit,fees,quantity,position,quote_age,execution_latency,
    gross_weight,fee_weight,liquidity_weight,inventory_weight,age_weight,latency_weight}=values;
   descriptor_valid=1;do @(posedge clock);while(!descriptor_ready);
   @(negedge clock);descriptor_valid=0;
  end
 endtask
 integer f,batches,n,frames,err,num,candidates,sats,rc,j,eligible;
 integer wi,di,dv;
 reg[303:0] wire_data,wire_frames[0:255];
 reg[63:0] seqs[0:255];
 reg eligibles[0:255];
 reg[31:0] buys[0:255],sells[0:255];
 reg[383:0] values[0:255];
 reg[31:0] v0,v1,v2,v3,v4,v5,v6,v7,v8,v9,v10,v11;
 reg[63:0] first,ex_seq;
 reg[31:0]ex_i,ex_b,ex_v,ex_s,ex_n,ex_q;
 reg[260:0] held;
 integer batch_start, total_frames=0,total_candidates=0;
 string vectors;
 initial begin
  if(!$value$plusargs("vectors=%s",vectors))vectors="stream_vectors.txt";
  f=$fopen(vectors,"r");if(!f)$fatal(1,"cannot open vectors");
  rc=$fscanf(f,"%d",batches);if(rc!=1)$fatal(1,"invalid vector file");
  #1;reset_n=0;repeat(4)@(negedge clock);reset_n=1;
  wait(batch_ready&&rx_ready);
  // Partial packet followed by a common reset must leave no stale data.
  start_batch(99);send_word(99,8'hff,1,0,0);
  reset_n=0;repeat(4)@(negedge clock);reset_n=1;wait(batch_ready&&rx_ready);
  for(b=0;b<batches;b=b+1)begin
   rc=$fscanf(f,"%d %d %d %d %d %h",frames,err,num,candidates,sats,first);
   if(rc!=6)$fatal(1,"batch header %0d",b);
   stress=b!=0;
   if(frames>256)$fatal(1,"vector batch too long");
   for(n=0;n<frames;n=n+1)begin
    rc=$fscanf(f,"%h %h %d %h %h %h %h %h %h %h %h %h %h %h %h %h %h",
      wire_data,seqs[n],eligible,buys[n],sells[n],v0,v1,v2,v3,v4,v5,v6,v7,v8,v9,v10,v11);
    if(rc!=17)$fatal(1,"bad frame vector %0d/%0d",b,n);
    wire_frames[n]=wire_data;eligibles[n]=eligible!=0;
    values[n]={v0,v1,v2,v3,v4,v5,v6,v7,v8,v9,v10,v11};
   end
   batch_start=cycles;start_batch(first);
   // Independent producers: words can fill the FIFO before descriptors arrive.
   fork
    begin
     for(wi=0;wi<frames;wi=wi+1)send_frame(wire_frames[wi],wi==frames-1);
    end
    begin
     if(stress)repeat(110)@(negedge clock);
     for(di=0;di<frames;di=di+1)begin
      if(stress)repeat(di%7)@(negedge clock);
      descriptor(seqs[di],eligibles[di],di==frames-1,buys[di],sells[di],values[di]);
     end
    end
   join
   wait(result_valid);@(negedge clock);
   if(accepted_word_count!==64'(5*frames)||fifo_level!==0||frame_count!==64'(frames)||candidate_count!==64'(candidates)||ranked_count!==64'(candidates)||saturated_count!==64'(sats))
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
       batch_ready||descriptor_ready)$fatal(1,"stalled result changed");
    end
    @(negedge clock);result_ready=1;@(posedge clock);@(negedge clock);result_ready=0;
   end
   if(!batch_ready)$fatal(1,"batch completion");
   if(orphan_words!=0||recovered_packets!=0)$fatal(1,"valid SOP stream unexpectedly repaired");
   total_frames+=frames;total_candidates+=candidates;
   $display("wide batch=%0d frames=%0d candidates=%0d cycles=%0d error=%0d fifo_peak=%0d word_stalls=%0d",b,frames,candidates,cycles-batch_start,err,fifo_high_water,input_stall_cycles);
  end
  if(rank_stalls==0||descriptor_stalls==0)$fatal(1,"stall coverage missing");
  $display("PASS CDC differential rx_half=%0d batches=%0d frames=%0d candidates=%0d rank_cycles=%0d rank_stalls=%0d descriptor_stalls=%0d rx_stalls=%0d",rx_half,batches,total_frames,total_candidates,cycles,rank_stalls,descriptor_stalls,word_stalls);
  stress=0;
  // Bad SOP-less traffic before a packet is not a descriptor-consuming event.
  // A missing TLAST is repaired at the next SOP with one synthetic invalid
  // beat; another valid packet closes the batch. Descriptor counts remain aligned.
  start_batch(55);
  fork
   begin
    send_word(123,8'hff,0,0,0);send_word(456,8'h3f,0,1,0);
    send_word(55,8'hff,1,0,0);send_word(12,8'hff,0,0,0);
    send_frame({16'h0001,32'd9,64'd1,64'd2,64'd3,64'd56},1);
   end
   begin
    repeat(25)@(negedge clock);
    descriptor(55,0,0,0,0,0);descriptor(56,0,1,0,0,0);
   end
  join
  wait(result_valid);@(negedge clock);
  if(!result_error||result_has_candidate||!result_last||frame_count!=2||accepted_word_count!=8||orphan_words!=2||recovered_packets!=1)
   $fatal(1,"SOP recovery counts failed: frames=%0d words=%0d orphan=%0d repairs=%0d",frame_count,accepted_word_count,orphan_words,recovered_packets);
  // Prequeue the next batch while results are stalled: CDC FIFO must not
  // allow the ranker to consume it prematurely. No new batch handshake yet.
  send_frame({16'h0001,32'd9,64'd1,64'd2,64'd3,64'd90},1);
  repeat(6)@(negedge clock);
  if(!result_valid||!result_error||frame_count!=2||batch_ready)$fatal(1,"early next batch consumed");
  result_ready=1;@(posedge clock);@(negedge clock);result_ready=0;
  start_batch(90);
  descriptor(90,0,1,0,0,0);wait(result_valid);@(negedge clock);
  if(result_error||result_has_candidate||!result_last||frame_count!=1||accepted_word_count!=5||orphan_words!=2||recovered_packets!=1)
   $fatal(1,"clean post-recovery batch failed");
  result_ready=1;@(posedge clock);@(negedge clock);result_ready=0;
  if(!batch_ready||fifo_level!=0)$fatal(1,"batch boundary leaked frames");
  $display("PASS CDC SOP recovery, orphan discard, prequeued next batch, reset");
  $fclose(f);$finish;
 end
 initial begin #20000000;$fatal(1,"timeout");end
endmodule
